// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

import static org.limitless.orderbook.OrderStore.NO_ORDER;

/**
 * The book of one instrument, made from what happens to its orders: all in the market, or only one's own. It follows a
 * market and matches nothing, so it is crossed if the messages say so. The same as the C++ version's OrderBook.
 *
 * For one thread, the same for all books that share a store. It allocates only when a side has more levels than ever
 * before; if there is no memory then, the change fails with an OutOfMemoryError and has changed nothing.
 *
 * A book that is no longer used leaves its orders in the store: clear it first if the store lives on.
 */
public final class OrderBook extends BookSides {
    private final OrderStore store;
    private final int number;
    private final boolean byOrder;
    private int first = NO_ORDER;  // of all its orders, only with Detail.BY_LEVEL

    public OrderBook(OrderStore store) { this(store, Detail.BY_LEVEL, 64); }

    /** @param levels how many price levels each side has room for before it must allocate */
    public OrderBook(OrderStore store, Detail detail, int levels) {
        super(levels);
        this.store = store;
        number = store.nextBook();
        byOrder = detail == Detail.BY_ORDER;
    }

    /** Adds an order behind the others at its price. */
    public Result add(long id, Side side, long price, long quantity) {
        if (quantity <= 0) return Result.QUANTITY;
        if (store.find(id) != NO_ORDER) return Result.DUPLICATE;
        if (store.size() == store.capacity()) return Result.FULL;
        (side == Side.BID ? bids : asks).makeRoom(price);  // before anything is changed, as it may fail
        int place = store.add(id);
        link(place);
        put(place, side == Side.BID, price, quantity);
        return Result.OK;
    }

    /** Takes off what was executed or cancelled, in part or all of it. What remains keeps its priority. */
    public Result reduce(long id, long quantity) {
        int place = placeOf(id);
        if (place == NO_ORDER) return Result.UNKNOWN;
        long remaining = store.quantity(place);
        if (quantity <= 0 || quantity > remaining) return Result.QUANTITY;
        if (quantity == remaining) {
            take(place);
            unlink(place);
            store.remove(place);
            return Result.OK;
        }
        SortedLevels levels = store.isBid(place) ? bids : asks;
        int level = levels.find(store.price(place));
        levels.setQuantity(level, levels.quantity(level) - quantity);
        store.setQuantity(place, remaining - quantity);
        changed(levels.depth);
        return Result.OK;
    }

    /** Removes what remains of an order. */
    public Result remove(long id) {
        int place = placeOf(id);
        if (place == NO_ORDER) return Result.UNKNOWN;
        take(place);
        unlink(place);
        store.remove(place);
        return Result.OK;
    }

    /** Replaces an order with one on the same side, behind the others at its price. The number may stay the same. */
    public Result replace(long id, long newId, long price, long quantity) {
        int place = placeOf(id);
        if (place == NO_ORDER) return Result.UNKNOWN;
        if (quantity <= 0) return Result.QUANTITY;
        if (newId != id && store.find(newId) != NO_ORDER) return Result.DUPLICATE;
        boolean bid = store.isBid(place);
        SortedLevels levels = bid ? bids : asks;
        // Before anything is changed, as it may fail. An order alone at its price leaves room for another level.
        if (levels.isFull() && levels.orders(levels.find(store.price(place))) > 1) levels.makeRoom(price);
        take(place);
        if (newId != id) store.renumber(place, newId);
        put(place, bid, price, quantity);
        return Result.OK;
    }

    /** Removes all orders of this book. */
    public void clear() {
        if (byOrder) {
            clear(bids);
            clear(asks);
        }
        else {
            removeFrom(first);
            first = NO_ORDER;
        }
        bids.clear();
        asks.clear();
        changed(0);
    }

    private void clear(SortedLevels levels) {
        for (int depth = 0; depth < levels.size(); depth++) removeFrom(levels.first(levels.get(depth)));
    }

    /** Removes an order and those linked after it from the store. */
    private void removeFrom(int place) {
        while (place != NO_ORDER) {
            int next = store.next(place);
            store.remove(place);
            place = next;
        }
    }

    /** Without the links by price, all orders of the book are linked, so that clear finds them. */
    private void link(int place) {
        if (byOrder) return;
        store.setPrevious(place, NO_ORDER);
        store.setNext(place, first);
        if (first != NO_ORDER) store.setPrevious(first, place);
        first = place;
    }

    private void unlink(int place) {
        if (byOrder) return;
        int previous = store.previous(place), next = store.next(place);
        if (previous == NO_ORDER) first = next;
        else store.setNext(previous, next);
        if (next != NO_ORDER) store.setPrevious(next, previous);
    }

    /** Shows an order until the next change. Returns false, and leaves the flyweight, if this book does not have it. */
    public boolean find(long id, Order order) { return show(placeOf(id), order); }

    /** Shows the first order in priority of a level of this book. Only with Detail.BY_ORDER. */
    public boolean first(Level level, Order order) {
        requireOrders();
        return show(level.first(), order);
    }

    /** Moves on to the next order at the same price, or returns false after the last. Only with Detail.BY_ORDER. */
    public boolean next(Order order) {
        requireOrders();
        return show(order.next(), order);
    }

    /** Returns the quantity before this order at its price, adding it up one by one. Only with Detail.BY_ORDER. */
    public long quantityAhead(Order order) {
        requireOrders();
        long sum = 0;
        for (int p = order.previous(); p != NO_ORDER; p = store.previous(p)) sum += store.quantity(p);
        return sum;
    }

    private boolean show(int place, Order order) {
        if (place == NO_ORDER) return false;
        store.wrap(order, place);
        return true;
    }

    private void requireOrders() {
        if (!byOrder) throw new IllegalStateException("the book is not by order");
    }

    private int placeOf(long id) {
        int place = store.find(id);
        return place != NO_ORDER && store.book(place) == number ? place : NO_ORDER;
    }

    private void put(int place, boolean bid, long price, long quantity) {
        store.set(place, number, bid, price, quantity);
        SortedLevels levels = bid ? bids : asks;
        int level = levels.findOrAdd(price);
        levels.setQuantity(level, levels.quantity(level) + quantity);
        levels.setOrders(level, levels.orders(level) + 1);
        if (byOrder) {
            int last = levels.last(level);
            store.setPrevious(place, last);
            store.setNext(place, NO_ORDER);
            if (last == NO_ORDER) levels.setFirst(level, place);
            else store.setNext(last, place);
            levels.setLast(level, place);
        }
        changed(levels.depth);
    }

    /** Takes an order out of its level, but not out of the store. */
    private void take(int place) {
        SortedLevels levels = store.isBid(place) ? bids : asks;
        int level = levels.find(store.price(place));
        changed(levels.depth);
        int orders = levels.orders(level) - 1;
        if (orders == 0) {
            levels.removeFound();
            return;
        }
        levels.setOrders(level, orders);
        levels.setQuantity(level, levels.quantity(level) - store.quantity(place));
        if (byOrder) {
            int previous = store.previous(place), next = store.next(place);
            if (previous == NO_ORDER) levels.setFirst(level, next);
            else store.setNext(previous, next);
            if (next == NO_ORDER) levels.setLast(level, previous);
            else store.setPrevious(next, previous);
        }
    }
}
