// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;


import java.nio.ByteBuffer;
import org.agrona.UnsafeApi;
import org.agrona.concurrent.UnsafeBuffer;

/**
 * The orders of any number of books on one thread, found by their numbers. The numbers must differ between all books
 * that share a store. If they are unique only within an instrument, give each book its own.
 *
 * Everything is allocated outside the heap when this is made. An order keeps its place until it is removed.
 */
public final class OrderStore {
    public static final int MAX_CAPACITY = 1 << 25;
    static final int NO_ORDER = -1;

    // A slot of the hash table: the number of an order, and its place or NO_ORDER.
    private static final int SLOT_ID = 0, SLOT_PLACE = 8, SLOT_LENGTH = 16;

    private final UnsafeBuffer orders, slots;  // these also keep the memory from being freed
    private final int capacity, mask, shift;
    private final long ordersAt, slotsAt;  // their addresses
    private int free, size, books;

    /** @param capacity from 1 to MAX_CAPACITY orders */
    public OrderStore(int capacity) {
        if (capacity < 1 || capacity > MAX_CAPACITY) throw new IllegalArgumentException("capacity");
        this.capacity = capacity;
        int count = Integer.highestOneBit(capacity * 2 - 1) * 2;  // at least twice as many, and a power of two
        mask = count - 1;
        shift = 64 - Integer.numberOfTrailingZeros(count);
        orders = new UnsafeBuffer(ByteBuffer.allocateDirect(capacity * Order.BLOCK_LENGTH));
        slots = new UnsafeBuffer(ByteBuffer.allocateDirect(count * SLOT_LENGTH));
        ordersAt = orders.addressOffset();
        slotsAt = slots.addressOffset();
        for (int slot = 0; slot < count; slot++) setPlaceOfSlot(slot, NO_ORDER);
        // The free places are linked.
        for (int place = 0; place < capacity; place++) setNext(place, place + 1 < capacity ? place + 1 : NO_ORDER);
    }

    public int size() { return size; }
    public int capacity() { return capacity; }

    /** Returns the place of an order in any book, or NO_ORDER. */
    int find(long id) { return placeOfSlot(slotOf(id)); }

    void wrap(Order order, int place) { order.wrap(orders, place * Order.BLOCK_LENGTH); }

    // The addresses are used as they are, which is faster than through the buffers. They are checked with -ea.
    private long orderAt(int place, int field) {
        assert place >= 0 && place < capacity : place;
        return ordersAt + place * Order.BLOCK_LENGTH + field;
    }
    private long slotAt(int slot, int field) {
        assert slot >= 0 && slot <= mask : slot;
        return slotsAt + slot * SLOT_LENGTH + field;
    }

    private long getLong(int place, int field) { return UnsafeApi.getLong(orderAt(place, field)); }
    private int getInt(int place, int field) { return UnsafeApi.getInt(orderAt(place, field)); }
    private void putInt(int place, int field, int value) {
        UnsafeApi.putInt(orderAt(place, field), value);
    }

    long price(int place) { return getLong(place, Order.PRICE); }
    long quantity(int place) { return getLong(place, Order.QUANTITY); }
    int book(int place) { return getInt(place, Order.BOOK); }
    int previous(int place) { return getInt(place, Order.PREVIOUS); }
    int next(int place) { return getInt(place, Order.NEXT); }
    boolean isBid(int place) { return UnsafeApi.getByte(orderAt(place, Order.SIDE)) == 0; }

    void setPrevious(int place, int previous) { putInt(place, Order.PREVIOUS, previous); }
    void setNext(int place, int next) { putInt(place, Order.NEXT, next); }
    void setQuantity(int place, long quantity) {
        UnsafeApi.putLong(orderAt(place, Order.QUANTITY), quantity);
    }

    void set(int place, int book, boolean bid, long price, long quantity) {
        UnsafeApi.putLong(orderAt(place, Order.PRICE), price);
        UnsafeApi.putLong(orderAt(place, Order.QUANTITY), quantity);
        UnsafeApi.putInt(orderAt(place, Order.BOOK), book);
        UnsafeApi.putByte(orderAt(place, Order.SIDE), (byte) (bid ? 0 : 1));
    }

    /**
     * Makes room for an order, of which only the number is set. There must be none with this number, and the store must
     * not be full.
     *
     * @return its place
     */
    int add(long id) {
        int place = free;
        int slot = slotOf(id);
        assert placeOfSlot(slot) == NO_ORDER;
        free = next(place);
        UnsafeApi.putLong(orderAt(place, Order.ID), id);
        setSlot(slot, id, place);
        size++;
        return place;
    }

    /** The place must have an order. */
    void remove(int place) {
        removeSlot(place);
        putInt(place, Order.BOOK, 0);
        setNext(place, free);
        free = place;
        size--;
    }

    /** Gives an order another number, which no order may have. It keeps its place and everything else. */
    void renumber(int place, long id) {
        removeSlot(place);
        int slot = slotOf(id);
        assert placeOfSlot(slot) == NO_ORDER;
        setSlot(slot, id, place);
        UnsafeApi.putLong(orderAt(place, Order.ID), id);
    }

    private void removeSlot(int place) {
        int hole = slotOf(getLong(place, Order.ID));
        assert placeOfSlot(hole) == place;
        // Moves later ones back over the hole, unless that would be before where the search for them starts.
        for (int i = hole + 1 & mask; placeOfSlot(i) != NO_ORDER; i = i + 1 & mask) {
            long id = idOfSlot(i);
            if ((i - home(id) & mask) >= (i - hole & mask)) {
                setSlot(hole, id, placeOfSlot(i));
                hole = i;
            }
        }
        setPlaceOfSlot(hole, NO_ORDER);
    }

    /** Numbers the books, from 1. */
    int nextBook() { return ++books; }

    /** Spreads the numbers, also those that are all multiples of something or have parts with a meaning. */
    int home(long id) {
        long hash = (id ^ id >>> 32) * 0x9E3779B97F4A7C15L;
        hash = (hash ^ hash >>> 32) * 0xBF58476D1CE4E5B9L;
        return (int) (hash >>> shift);
    }

    /** Where the order is, or else the empty slot where it would be. At most half of the slots are used. */
    private int slotOf(long id) {
        int slot = home(id);
        while (placeOfSlot(slot) != NO_ORDER && idOfSlot(slot) != id) slot = slot + 1 & mask;
        return slot;
    }

    private long idOfSlot(int slot) { return UnsafeApi.getLong(slotAt(slot, SLOT_ID)); }
    private int placeOfSlot(int slot) { return UnsafeApi.getInt(slotAt(slot, SLOT_PLACE)); }
    private void setPlaceOfSlot(int slot, int place) { UnsafeApi.putInt(slotAt(slot, SLOT_PLACE), place); }
    private void setSlot(int slot, long id, int place) {
        UnsafeApi.putLong(slotAt(slot, SLOT_ID), id);
        setPlaceOfSlot(slot, place);
    }
}
