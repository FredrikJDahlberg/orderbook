// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

/** Books that are slow and simple, to compare the others with. They share nothing with them but the types. */
class ReferenceBooks
{
  public:
    struct Entry
    {
        OrderId id;
        Quantity quantity;
    };
    using Queue = std::vector<Entry>;
    using Levels = std::map<Price, Queue>; // the best first: the prices of bids are negated

    ReferenceBooks(const std::size_t books, const std::size_t capacity) : m_books(books), m_capacity(capacity)
    {}

    Result add(const std::size_t book, const OrderId id, const Side side, const Price price, const Quantity quantity)
    {
        if (quantity == 0)
        {
            return Result::QUANTITY;
        }
        if (m_orders.contains(id))
        {
            return Result::DUPLICATE;
        }
        if (m_orders.size() == m_capacity)
        {
            return Result::FULL;
        }
        m_orders[id] = { book, side, price };
        levels(book, side)[keyOf(side, price)].push_back({ id, quantity });
        return Result::OK;
    }

    Result reduce(const std::size_t book, const OrderId id, const Quantity quantity)
    {
        if (!has(book, id))
        {
            return Result::UNKNOWN;
        }
        Entry& entry = *entryOf(id);
        if (quantity == 0 || quantity > entry.quantity)
        {
            return Result::QUANTITY;
        }
        if (quantity == entry.quantity)
        {
            return remove(book, id);
        }
        entry.quantity -= quantity;
        return Result::OK;
    }

    Result remove(const std::size_t book, const OrderId id)
    {
        if (!has(book, id))
        {
            return Result::UNKNOWN;
        }
        const Where where = m_orders[id];
        const Price key = keyOf(where.side, where.price);
        Queue& queue = levels(book, where.side)[key];
        queue.erase(entryOf(id));
        if (queue.empty())
        {
            levels(book, where.side).erase(key);
        }
        m_orders.erase(id);
        return Result::OK;
    }

    Result replace(const std::size_t book, const OrderId id, const OrderId newId, const Price price,
                   const Quantity quantity)
    {
        if (!has(book, id))
        {
            return Result::UNKNOWN;
        }
        if (quantity == 0)
        {
            return Result::QUANTITY;
        }
        if (id != newId && m_orders.contains(newId))
        {
            return Result::DUPLICATE;
        }
        const Side side = m_orders[id].side;
        remove(book, id);
        return add(book, newId, side, price, quantity);
    }

    void clear(const std::size_t book)
    {
        std::erase_if(m_orders, [&](const auto& order) { return order.second.book == book; });
        m_books[book] = {};
    }

    [[nodiscard]] const Levels& levels(const std::size_t book, const Side side) const
    {
        return m_books[book].sides[static_cast<std::size_t>(side)];
    }

    /** @return what remains of an order in any book, or 0 */
    [[nodiscard]] Quantity quantityOf(const OrderId id)
    {
        return m_orders.contains(id) ? entryOf(id)->quantity : 0;
    }

    [[nodiscard]] std::size_t size() const
    {
        return m_orders.size();
    }

    static Price keyOf(const Side side, const Price price)
    {
        return side == Side::BID ? -price : price;
    }

  private:
    struct Where
    {
        std::size_t book;
        Side side;
        Price price;
    };

    struct Book
    {
        Levels sides[2];
    };

    [[nodiscard]] bool has(const std::size_t book, const OrderId id) const
    {
        const auto found = m_orders.find(id);
        return found != m_orders.end() && found->second.book == book;
    }

    Levels& levels(const std::size_t book, const Side side)
    {
        return m_books[book].sides[static_cast<std::size_t>(side)];
    }

    Queue::iterator entryOf(const OrderId id)
    {
        const Where& where = m_orders[id];
        Queue& queue = levels(where.book, where.side)[keyOf(where.side, where.price)];
        return std::find_if(queue.begin(), queue.end(), [&](const Entry& entry) { return entry.id == id; });
    }

    std::vector<Book> m_books;
    std::unordered_map<OrderId, Where> m_orders;
    std::size_t m_capacity;
};

/** @return whether both have the same levels, and with Detail::BY_ORDER the same orders by the same priority */
template<typename Book>
bool isSame(const Book& book, const ReferenceBooks& reference, const std::size_t number,
            const std::size_t most = static_cast<std::size_t>(-1))
{
    for (const Side side : { Side::BID, Side::ASK })
    {
        const auto& levels = reference.levels(number, side);
        if (book.depth(side) != levels.size() || (levels.empty() && book.best(side) != nullptr))
        {
            return false;
        }
        std::size_t depth = 0;
        for (auto expected = levels.begin(); expected != levels.end() && depth < most; ++expected, ++depth)
        {
            const Level* const level = book.level(side, depth);
            Quantity quantity = 0;
            for (const auto& entry : expected->second)
            {
                quantity += entry.quantity;
            }
            if (level == nullptr || ReferenceBooks::keyOf(side, level->price) != expected->first ||
                level->quantity != quantity || level->orders != expected->second.size())
            {
                return false;
            }
            if constexpr (requires { book.forEachOrder(*level, [](const auto&) {}); })
            {
                std::size_t i = 0;
                Quantity ahead = 0;
                bool isEqual = true;
                book.forEachOrder(*level, [&](const auto& order) {
                    isEqual = isEqual && i < expected->second.size() && order.id == expected->second[i].id &&
                              order.quantity == expected->second[i].quantity && order.price == level->price &&
                              order.side == side && (i >= 20 || book.quantityAhead(order) == ahead);
                    ahead += order.quantity;
                    ++i;
                });
                if (!isEqual || i != expected->second.size())
                {
                    return false;
                }
            }
        }
    }
    return true;
}

}
