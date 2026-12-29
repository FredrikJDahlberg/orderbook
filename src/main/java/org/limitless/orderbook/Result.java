// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

/** What became of a change. Unless it is OK, nothing was changed. */
public enum Result {
    OK,
    /** There is an order with this number. */
    DUPLICATE,
    /** The book has no such order. */
    UNKNOWN,
    /** It is not positive, or more than what remains of the order. */
    QUANTITY,
    /** There is no room for more orders. */
    FULL
}
