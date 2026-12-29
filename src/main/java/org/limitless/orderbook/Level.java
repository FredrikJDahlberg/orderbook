// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

import org.agrona.DirectBuffer;

/**
 * Shows all orders at one price. This is a flyweight: it reads from the memory of the book that it was last given to, so
 * one can be used again and again. What it shows holds until that book changes: copy what must be kept.
 */
public final class Level {
    // The same layout as the C++ version's Level, in the machine's byte order.
    static final int PRICE = 0, QUANTITY = 8, ORDERS = 16;
    static final int FIRST = 20, LAST = 24;  // places in the OrderStore, kept only by a book with Detail.BY_ORDER
    static final int BLOCK_LENGTH = 32;

    private DirectBuffer buffer;
    private int offset;

    void wrap(DirectBuffer buffer, int offset) {
        this.buffer = buffer;
        this.offset = offset;
    }

    /** In whatever unit the feed has. */
    public long price() { return buffer.getLong(offset + PRICE); }
    public long quantity() { return buffer.getLong(offset + QUANTITY); }
    public int orders() { return buffer.getInt(offset + ORDERS); }
    int first() { return buffer.getInt(offset + FIRST); }
    int last() { return buffer.getInt(offset + LAST); }

    @Override public String toString() {
        return buffer == null ? "no level" : quantity() + " @ " + price() + " (" + orders() + ")";
    }
}
