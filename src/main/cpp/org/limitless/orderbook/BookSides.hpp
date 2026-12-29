// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>

#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

/** What endOfEvent() returns if nothing has changed. */
inline constexpr std::size_t UNCHANGED = std::numeric_limits<std::size_t>::max();

/** What can be read from any book. */
template<typename Levels>
class BookSides
{
  public:
    /** @return the best price level, or nullptr if there is none or the book is not valid */
    [[nodiscard]] const Level* best(const Side side) const
    {
        return level(side, 0);
    }

    /**
     * @param depth 0 for the best
     * @return the level until the next change, or nullptr if there is none or the book is not valid
     */
    [[nodiscard]] const Level* level(const Side side, const std::size_t depth) const
    {
        const Levels& levels = m_sides[static_cast<std::size_t>(side)];
        return m_isValid && depth < levels.size() ? &levels[depth] : nullptr;
    }

    /** @return the number of price levels, also if the book is not valid */
    [[nodiscard]] std::size_t depth(const Side side) const
    {
        return m_sides[static_cast<std::size_t>(side)].size();
    }

    [[nodiscard]] bool isValid() const
    {
        return m_isValid;
    }

    /**
     * After messages were lost, the book must not be read until it is right again: make it invalid, clear it, apply a
     * snapshot, and then make it valid. It takes changes all the while.
     */
    void setValid(const bool isValid)
    {
        if (m_isValid != isValid)
        {
            m_isValid = isValid;
            m_changed = 0;
        }
    }

    /**
     * Call this when all changes of an event were made, and read the book only then: it may be crossed in between.
     *
     * @return the place from the best of the first level, on either side, that may have changed since the last call, or
     *         UNCHANGED. Who reads the best 5 levels need not look if it is 5 or more.
     */
    [[nodiscard]] std::size_t endOfEvent()
    {
        const std::size_t changed = m_changed;
        m_changed = UNCHANGED;
        return changed;
    }

  protected:
    explicit BookSides(const std::size_t levels) : m_sides{ Levels(Side::BID, levels), Levels(Side::ASK, levels) }
    {}

    [[nodiscard]] Levels& levels(const Side side)
    {
        return m_sides[static_cast<std::size_t>(side)];
    }

    void changed(const std::size_t depth)
    {
        m_changed = std::min(m_changed, depth);
    }

  private:
    std::array<Levels, 2> m_sides;
    std::size_t m_changed = UNCHANGED;
    bool m_isValid = true;
};

}
