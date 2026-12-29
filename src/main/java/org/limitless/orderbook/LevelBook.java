// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

/** The book of one instrument for a feed that sends price levels instead of orders. For one thread. */
public final class LevelBook extends BookSides {
    public LevelBook() { this(64); }

    /** @param levels how many price levels each side has room for before it must allocate */
    public LevelBook(int levels) { super(levels); }

    /**
     * Sets what there is at a price. A quantity of 0 removes the level.
     *
     * @param orders the number of orders, or 0 if the feed does not tell
     */
    public void set(Side side, long price, long quantity, int orders) {
        if (quantity < 0) throw new IllegalArgumentException("quantity");
        SortedLevels levels = levels(side);
        if (quantity == 0) {
            if (levels.find(price) != SortedLevels.NO_LEVEL) {
                levels.removeFound();
                changed(levels.depth);
            }
            return;
        }
        int level = levels.findOrAdd(price);
        levels.setQuantity(level, quantity);
        levels.setOrders(level, orders);
        changed(levels.depth);
    }

    public void clear() {
        bids.clear();
        asks.clear();
        changed(0);
    }
}
