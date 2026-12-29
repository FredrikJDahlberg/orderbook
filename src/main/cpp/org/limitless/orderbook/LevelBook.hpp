// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>

#include "org/limitless/orderbook/BookSides.hpp"
#include "org/limitless/orderbook/SortedLevels.hpp"
#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

/** The book of one instrument for a feed that sends price levels instead of orders. For one thread. */
template<typename Levels = SortedLevels>
class LevelBook : public BookSides<Levels>
{
  public:
    /** @param levels how many price levels each side has room for before it must allocate */
    explicit LevelBook(const std::size_t levels = 64) : BookSides<Levels>(levels)
    {}

    /**
     * Sets what there is at a price. A quantity of 0 removes the level.
     *
     * @param orders the number of orders, or 0 if the feed does not tell
     */
    void set(const Side side, const Price price, const Quantity quantity, const std::uint32_t orders = 0) noexcept
    {
        Levels& levels = this->levels(side);
        if (quantity == 0)
        {
            if (const LevelPlace at = levels.find(price); at.level != nullptr)
            {
                levels.remove(at);
                this->changed(at.depth);
            }
            return;
        }
        const LevelPlace at = levels.findOrAdd(price);
        at.level->quantity = quantity;
        at.level->orders = orders;
        this->changed(at.depth);
    }

    void clear() noexcept
    {
        this->levels(Side::BID).clear();
        this->levels(Side::ASK).clear();
        this->changed(0);
    }
};

}
