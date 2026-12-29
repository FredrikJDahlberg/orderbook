// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <iterator>
#include <map>

#include "org/limitless/orderbook/SortedLevels.hpp"
#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

/** Levels in a tree, to compare SortedLevels with. It does not tell the depth of a change, which would take time. */
class MapLevels
{
  public:
    MapLevels(const Side side, std::size_t) : m_sign(side == Side::BID ? -1 : 1)
    {}

    [[nodiscard]] std::size_t size() const
    {
        return m_levels.size();
    }

    [[nodiscard]] const Level& operator[](const std::size_t depth) const
    {
        return std::next(m_levels.begin(), static_cast<std::ptrdiff_t>(depth))->second;
    }

    [[nodiscard]] LevelPlace find(const Price price)
    {
        const auto found = m_levels.find(price * m_sign);
        return { found == m_levels.end() ? nullptr : &found->second, 0 };
    }

    [[nodiscard]] LevelPlace findOrAdd(const Price price)
    {
        const auto [at, isNew] = m_levels.try_emplace(price * m_sign);
        at->second.price = price;
        return { &at->second, 0 };
    }

    void remove(const LevelPlace& at)
    {
        m_levels.erase(at.level->price * m_sign);
    }

    void clear()
    {
        m_levels.clear();
    }

  private:
    std::map<Price, Level> m_levels;
    Price m_sign;
};

/** No levels at all. What then remains is the time that the orders take, so no way to keep levels can do better. */
class NoLevels
{
  public:
    NoLevels(Side, std::size_t)
    {}

    [[nodiscard]] std::size_t size() const
    {
        return 0;
    }

    [[nodiscard]] const Level& operator[](std::size_t) const
    {
        return m_level;
    }

    [[nodiscard]] LevelPlace find(Price)
    {
        return { &m_level, 0 };
    }

    [[nodiscard]] LevelPlace findOrAdd(Price)
    {
        return { &m_level, 0 };
    }

    void remove(const LevelPlace&)
    {}

    void clear()
    {}

  private:
    Level m_level;
};

}
