// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;


import java.nio.ByteBuffer;
import org.agrona.UnsafeApi;
import org.agrona.concurrent.UnsafeBuffer;

/**
 * The price levels of one side. Their prices are in a sorted array with the best last, next to an array that tells where
 * each level is. Most changes are near the best price, so few prices are moved when one comes or goes there, and the
 * search starts from that end. The same as the C++ version's SortedLevels.
 *
 * All of it is in one piece of memory outside the heap: the prices, then the places, then the levels. Allocates only
 * when there are more levels than ever before. A level is given as its offset, until the next one is added.
 */
final class SortedLevels {
    static final int NO_LEVEL = -1;
    private static final int STEPS = 16;  // looked at one by one, before the rest is halved
    private static final int ROOM_LENGTH = Long.BYTES + Integer.BYTES + Level.BLOCK_LENGTH;

    private UnsafeBuffer buffer;  // the prices in it ascend: those of asks are negated. Also keeps the memory
    private int room, places, levels;  // the offsets of the last two parts
    private long address;
    private int size;
    private int used;  // how many of the levels have been in use
    private int free = OrderStore.NO_ORDER;  // the first free place; each has the next one in Level.FIRST
    private final int sign;

    /** How many levels are better than the price that was last looked for. */
    int depth;

    SortedLevels(Side side, int room) {
        sign = side == Side.BID ? 1 : -1;
        allocate(Math.max(2, room + 1 & ~1));  // even, so that the levels are aligned to 8 bytes
    }

    private void allocate(int room) {
        // First, as it may fail: then nothing has changed.
        buffer = new UnsafeBuffer(ByteBuffer.allocateDirect(Math.multiplyExact(room, ROOM_LENGTH)));
        this.room = room;
        address = buffer.addressOffset();
        places = room * Long.BYTES;
        levels = places + room * Integer.BYTES;
    }

    int size() { return size; }

    /** Whether another level needs more memory. */
    boolean isFull() { return size == room; }

    /** The depth is 0 for the best, and less than size(). */
    int get(int depth) { return offset(place(size - 1 - depth)); }

    void wrap(Level level, int offset) { level.wrap(buffer, offset); }

    /** Returns NO_LEVEL if there is none at this price. Sets depth. */
    int find(long price) {
        long key = price * sign;
        int end = endOf(key);
        depth = size - end;
        return end != 0 && key(end - 1) == key ? offset(place(end - 1)) : NO_LEVEL;
    }

    /** Makes sure that findOrAdd(price) will not allocate. If there is no memory, this fails and changes nothing. */
    void makeRoom(long price) {
        if (size == room && find(price) == NO_LEVEL) grow();
    }

    /** The level is made if there is none, without orders. If there is no memory, nothing is changed. Sets depth. */
    int findOrAdd(long price) {
        long key = price * sign;
        int end = endOf(key);
        depth = size - end;
        if (end != 0 && key(end - 1) == key) return offset(place(end - 1));
        if (size == room) grow();
        int place = free;
        if (place == OrderStore.NO_ORDER) place = used++;
        else free = first(offset(place));
        move(end, end + 1, size - end);
        set(end, key, place);
        size++;
        int level = offset(place);
        UnsafeApi.putLong(at(level + Level.PRICE), price);
        setQuantity(level, 0);
        setOrders(level, 0);
        setFirst(level, OrderStore.NO_ORDER);
        setLast(level, OrderStore.NO_ORDER);
        return level;
    }

    /** Removes the level that find or findOrAdd returned last. */
    void removeFound() {
        int at = size - 1 - depth;
        int place = place(at);
        setFirst(offset(place), free);
        free = place;
        move(at + 1, at, depth);
        size--;
    }

    void clear() {
        size = used = 0;
        free = OrderStore.NO_ORDER;
    }

    /** The address is used as it is, which is faster than through the buffer. It is checked with -ea. */
    private long at(int offset) {
        assert offset >= 0 && offset <= buffer.capacity() - Integer.BYTES : offset;
        return address + offset;
    }

    long quantity(int level) { return UnsafeApi.getLong(at(level + Level.QUANTITY)); }
    int orders(int level) { return UnsafeApi.getInt(at(level + Level.ORDERS)); }
    int first(int level) { return UnsafeApi.getInt(at(level + Level.FIRST)); }
    int last(int level) { return UnsafeApi.getInt(at(level + Level.LAST)); }

    void setQuantity(int level, long quantity) { UnsafeApi.putLong(at(level + Level.QUANTITY), quantity); }
    void setOrders(int level, int orders) { UnsafeApi.putInt(at(level + Level.ORDERS), orders); }
    void setFirst(int level, int first) { UnsafeApi.putInt(at(level + Level.FIRST), first); }
    void setLast(int level, int last) { UnsafeApi.putInt(at(level + Level.LAST), last); }

    /** How many keys are at most this one. */
    private int endOf(long key) {
        int end = size;
        for (int stop = Math.max(0, end - STEPS); end > stop; end--) {
            if (key(end - 1) <= key) return end;
        }
        int low = 0;
        while (low < end) {
            int middle = (low + end) >>> 1;
            if (key(middle) <= key) low = middle + 1;
            else end = middle;
        }
        return low;
    }

    private long key(int i) { return UnsafeApi.getLong(at(i * Long.BYTES)); }
    private int place(int i) { return UnsafeApi.getInt(at(places + i * Integer.BYTES)); }
    private void set(int i, long key, int place) {
        UnsafeApi.putLong(at(i * Long.BYTES), key);
        UnsafeApi.putInt(at(places + i * Integer.BYTES), place);
    }
    /** Moves prices and places by one, for a new level or over a removed one. Most often there are none or very few. */
    private void move(int from, int to, int count) {
        if (count > STEPS) {
            buffer.putBytes(to * Long.BYTES, buffer, from * Long.BYTES, count * Long.BYTES);
            buffer.putBytes(places + to * Integer.BYTES, buffer, places + from * Integer.BYTES, count * Integer.BYTES);
        }
        else if (to > from) {
            for (int i = count - 1; i >= 0; i--) set(to + i, key(from + i), place(from + i));
        }
        else {
            for (int i = 0; i < count; i++) set(to + i, key(from + i), place(from + i));
        }
    }
    private int offset(int place) { return levels + place * Level.BLOCK_LENGTH; }

    private void grow() {
        UnsafeBuffer old = buffer;
        int oldRoom = room, oldPlaces = places, oldLevels = levels;
        allocate(Math.max(16, Math.multiplyExact(room, 2)));
        buffer.putBytes(0, old, 0, oldRoom * Long.BYTES);
        buffer.putBytes(places, old, oldPlaces, oldRoom * Integer.BYTES);
        buffer.putBytes(levels, old, oldLevels, oldRoom * Level.BLOCK_LENGTH);
    }
}
