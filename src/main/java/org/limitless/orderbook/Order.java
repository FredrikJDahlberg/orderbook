// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

import org.agrona.DirectBuffer;

/**
 * Shows an order. This is a flyweight: it reads from the memory of the OrderStore, so one can be used again and again.
 * What it shows holds until a book of that store changes: copy what must be kept.
 */
public final class Order {
    // The same layout as the C++ version's Order, in the machine's byte order.
    static final int ID = 0, PRICE = 8, QUANTITY = 16;
    static final int BOOK = 24;  // 0 for a free place
    static final int PREVIOUS = 28, NEXT = 32;  // the orders before and after it: see OrderBook.link
    static final int SIDE = 36;
    static final int BLOCK_LENGTH = 40;

    private DirectBuffer buffer;
    private int offset;

    void wrap(DirectBuffer buffer, int offset) {
        this.buffer = buffer;
        this.offset = offset;
    }

    public long id() { return buffer.getLong(offset + ID); }
    public long price() { return buffer.getLong(offset + PRICE); }
    /** What remains of it. */
    public long quantity() { return buffer.getLong(offset + QUANTITY); }
    public Side side() { return buffer.getByte(offset + SIDE) == 0 ? Side.BID : Side.ASK; }
    int previous() { return buffer.getInt(offset + PREVIOUS); }
    int next() { return buffer.getInt(offset + NEXT); }

    @Override public String toString() {
        return buffer == null ? "no order" : id() + ": " + side() + " " + quantity() + " @ " + price();
    }
}
