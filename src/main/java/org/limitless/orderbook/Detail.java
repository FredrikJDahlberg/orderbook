// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

/** What an {@link OrderBook} keeps. */
public enum Detail {
    /** The quantity and number of orders at each price. */
    BY_LEVEL,
    /** Also which orders, by priority. */
    BY_ORDER
}
