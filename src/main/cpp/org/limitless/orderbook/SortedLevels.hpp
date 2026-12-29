// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

/** A price level, and how many levels are better. */
struct LevelPlace
{
    Level* level = nullptr;
    std::size_t depth = 0;
};

/**
 * The price levels of one side. Their prices are in a sorted array with the best last, next to an array that tells
 * where each level is. Most changes are near the best price, so few prices are moved when one comes or goes there, and
 * the search starts from that end. The levels themselves are not moved, which makes changes far from the best cheaper.
 *
 * Allocates only when there are more levels than ever before.
 */
class SortedLevels
{
  public:
    SortedLevels(const Side side, const std::size_t room) : m_sign(side == Side::BID ? 1 : -1)
    {
        m_keys.reserve(room);
        m_places.reserve(room);
        m_levels.reserve(room);
    }

    [[nodiscard]] std::size_t size() const
    {
        return m_keys.size();
    }

    /** @param depth 0 for the best, and less than size() */
    [[nodiscard]] const Level& operator[](const std::size_t depth) const
    {
        return m_levels[m_places[m_places.size() - 1 - depth]];
    }

    /** The level is nullptr if there is none at this price. */
    [[nodiscard]] LevelPlace find(const Price price)
    {
        const Price key = price * m_sign;
        const std::size_t end = endOf(key);
        const bool isFound = end != 0 && m_keys[end - 1] == key;
        return { isFound ? &m_levels[m_places[end - 1]] : nullptr, m_keys.size() - end };
    }

    /** The level is made if there is none, without orders. */
    [[nodiscard]] LevelPlace findOrAdd(const Price price)
    {
        const Price key = price * m_sign;
        const std::size_t end = endOf(key);
        const std::size_t depth = m_keys.size() - end;
        if (end != 0 && m_keys[end - 1] == key)
        {
            return { &m_levels[m_places[end - 1]], depth };
        }
        const std::uint32_t place = takePlace();
        m_levels[place].price = price;
        m_keys.insert(m_keys.begin() + static_cast<std::ptrdiff_t>(end), key);
        m_places.insert(m_places.begin() + static_cast<std::ptrdiff_t>(end), place);
        return { &m_levels[place], depth };
    }

    /** @param at what find or findOrAdd returned, with no other change since */
    void remove(const LevelPlace& at)
    {
        const auto i = static_cast<std::ptrdiff_t>(m_keys.size() - 1 - at.depth);
        const std::uint32_t place = m_places[static_cast<std::size_t>(i)];
        m_levels[place].first = m_free;
        m_free = place;
        m_keys.erase(m_keys.begin() + i);
        m_places.erase(m_places.begin() + i);
    }

    void clear()
    {
        m_keys.clear();
        m_places.clear();
        m_levels.clear();
        m_free = NO_PLACE;
    }

  private:
    static constexpr std::size_t STEPS = 16; // looked at one by one, before the rest is halved
    static constexpr std::uint32_t NO_PLACE = NO_ORDER;

    /** How many keys are at most this one. */
    [[nodiscard]] std::size_t endOf(const Price key) const
    {
        std::size_t end = m_keys.size();
        const std::size_t stop = end > STEPS ? end - STEPS : 0;
        for (; end > stop; --end)
        {
            if (m_keys[end - 1] <= key)
            {
                return end;
            }
        }
        const auto begin = m_keys.begin();
        return static_cast<std::size_t>(std::upper_bound(begin, begin + static_cast<std::ptrdiff_t>(end), key) - begin);
    }

    /** A place for a level that has nothing in it yet. */
    [[nodiscard]] std::uint32_t takePlace()
    {
        if (m_free == NO_PLACE)
        {
            m_levels.emplace_back();
            return static_cast<std::uint32_t>(m_levels.size() - 1);
        }
        const std::uint32_t place = m_free;
        m_free = m_levels[place].first;
        m_levels[place] = {};
        return place;
    }

    std::vector<Price> m_keys; // ascending: the prices of asks are negated
    std::vector<std::uint32_t> m_places;
    std::vector<Level> m_levels;
    std::uint32_t m_free = NO_PLACE; // the first free place; each has the next one in Level::first
    Price m_sign;
};

}
