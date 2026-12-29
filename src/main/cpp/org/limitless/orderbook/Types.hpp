// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace org::limitless::orderbook {

using OrderId = std::uint64_t;
/** In whatever unit the feed has. The lowest value there is cannot be used. */
using Price = std::int64_t;
using Quantity = std::uint64_t;

enum class Side : std::uint8_t
{
    BID,
    ASK
};

/** What became of a change. Unless it is OK, nothing was changed. */
enum class Result : std::uint8_t
{
    OK,
    DUPLICATE, // there is an order with this number
    UNKNOWN,   // the book has no such order
    QUANTITY,  // it is 0, or more than what remains of the order
    FULL       // there is no room for more orders
};

inline constexpr std::uint32_t NO_ORDER = std::numeric_limits<std::uint32_t>::max();

/** All orders at one price. */
struct Level
{
    Price price = 0;
    Quantity quantity = 0;
    std::uint32_t orders = 0;
    // Places in the OrderStore, kept only by a book with Detail::BY_ORDER.
    std::uint32_t first = NO_ORDER;
    std::uint32_t last = NO_ORDER;
};

}
