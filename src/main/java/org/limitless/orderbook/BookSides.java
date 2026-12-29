// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

/** What can be read from any book. */
public abstract sealed class BookSides permits OrderBook, LevelBook {
    /** What {@link #endOfEvent} returns if nothing has changed. */
    public static final int UNCHANGED = Integer.MAX_VALUE;

    final SortedLevels bids, asks;
    private int changed = UNCHANGED;
    private boolean valid = true;

    BookSides(int levels) {
        if (levels < 0) throw new IllegalArgumentException("levels");
        bids = new SortedLevels(Side.BID, levels);
        asks = new SortedLevels(Side.ASK, levels);
    }

    /** Shows the best price level, like {@link #level} with depth 0. */
    public final boolean best(Side side, Level level) { return level(side, 0, level); }

    /**
     * Shows a price level until the next change. Returns false, and leaves the flyweight, if there is none or the book is
     * not valid.
     *
     * @param depth 0 for the best
     */
    public final boolean level(Side side, int depth, Level level) {
        SortedLevels levels = levels(side);
        if (!valid || depth < 0 || depth >= levels.size()) return false;
        levels.wrap(level, levels.get(depth));
        return true;
    }

    /** Returns the number of price levels, also if the book is not valid. */
    public final int depth(Side side) { return levels(side).size(); }

    public final boolean isValid() { return valid; }

    /**
     * After messages were lost, the book must not be read until it is right again: make it invalid, clear it, apply a
     * snapshot, and then make it valid. It takes changes all the while.
     */
    public final void setValid(boolean valid) {
        if (this.valid != valid) {
            this.valid = valid;
            changed = 0;
        }
    }

    /**
     * Call this when all changes of an event were made, and read the book only then: it may be crossed in between.
     *
     * @return the place from the best of the first level, on either side, that may have changed since the last call, or
     *         UNCHANGED. Who reads the best 5 levels need not look if it is 5 or more.
     */
    public final int endOfEvent() {
        int result = changed;
        changed = UNCHANGED;
        return result;
    }

    final SortedLevels levels(Side side) { return side == Side.BID ? bids : asks; }

    final void changed(int depth) { changed = Math.min(changed, depth); }
}
