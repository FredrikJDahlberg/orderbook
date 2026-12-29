// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

import org.limitless.orderbook.*;

public final class Example {
    public static void main(String[] args) {
        var store = new OrderStore(1_000_000);  // room for the live orders of all books that share it
        var ericsson = new OrderBook(store);
        Level bid = new Level(), ask = new Level();  // flyweights, to be used again and again

        // Prices are integers in whatever unit the feed has, here 1/10,000.
        boolean right = ericsson.add(17, Side.BID, 99_4000, 500) == Result.OK  // a new order
                && ericsson.add(18, Side.ASK, 99_5000, 300) == Result.OK
                && ericsson.reduce(17, 200) == Result.OK;  // partly executed or cancelled
        if (!right) throw new IllegalStateException("messages were lost, or there is no room");

        // 0 if the best level of a side may have changed
        if (ericsson.endOfEvent() == 0 && ericsson.best(Side.BID, bid) && ericsson.best(Side.ASK, ask))
            System.out.println(bid.quantity() + " at " + bid.price() + ", " + ask.quantity() + " at " + ask.price());
    }
}
