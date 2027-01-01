// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>

#include "org/limitless/orderbook/BookSides.hpp"
#include "org/limitless/orderbook/OrderStore.hpp"
#include "org/limitless/orderbook/SortedLevels.hpp"
#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

enum class Detail : std::uint8_t
{
    BY_LEVEL, // the quantity and number of orders at each price
    BY_ORDER  // also which orders, by priority
};

/**
 * The book of one instrument, made from what happens to its orders: all in the market, or only one's own. It follows a
 * market and matches nothing, so it is crossed if the messages say so.
 *
 * For one thread, the same for all books that share a store. It allocates only when a side has more levels than ever
 * before; if there is no memory then, the program ends.
 *
 * A book that is destroyed leaves its orders in the store: clear it first if the store lives on.
 */
template<Detail DETAIL = Detail::BY_LEVEL, typename Levels = SortedLevels>
class OrderBook : public BookSides<Levels>
{
  public:
    /**
     * @param store must outlive the book
     * @param levels how many price levels each side has room for before it must allocate
     */
    explicit OrderBook(OrderStore& store, const std::size_t levels = 64) :
      BookSides<Levels>(levels),
      m_store(&store),
      m_number(store.nextBook())
    {}

    // Its orders are in the store under its number, so there can be only one. It can be moved into a vector.
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;
    OrderBook(OrderBook&&) = default;
    OrderBook& operator=(OrderBook&&) = delete;

    /** Adds an order behind the others at its price. */
    [[nodiscard]] Result add(const OrderId id, const Side side, const Price price, const Quantity quantity) noexcept
    {
        if (quantity == 0)
        {
            return Result::QUANTITY;
        }
        std::uint32_t place = NO_ORDER;
        if (const Result result = m_store->add(id, place); result != Result::OK)
        {
            return result;
        }
        link(place);
        put(place, side, price, quantity);
        return Result::OK;
    }

    /** Takes off what was executed or cancelled, in part or all of it. What remains keeps its priority. */
    [[nodiscard]] Result reduce(const OrderId id, const Quantity quantity) noexcept
    {
        const std::uint32_t place = placeOf(id);
        if (place == NO_ORDER)
        {
            return Result::UNKNOWN;
        }
        Order& order = (*m_store)[place];
        if (quantity == 0 || quantity > order.quantity)
        {
            return Result::QUANTITY;
        }
        if (quantity == order.quantity)
        {
            take(place);
            unlink(place);
            m_store->remove(place);
            return Result::OK;
        }
        const LevelPlace at = this->levels(order.side).find(order.price);
        assert(at.level != nullptr);
        at.level->quantity -= quantity;
        order.quantity -= quantity;
        this->changed(at.depth);
        return Result::OK;
    }

    /** Removes what remains of an order. */
    [[nodiscard]] Result remove(const OrderId id) noexcept
    {
        const std::uint32_t place = placeOf(id);
        if (place == NO_ORDER)
        {
            return Result::UNKNOWN;
        }
        take(place);
        unlink(place);
        m_store->remove(place);
        return Result::OK;
    }

    /** Replaces an order with one on the same side, behind the others at its price. The number may stay the same. */
    [[nodiscard]] Result replace(const OrderId id, const OrderId newId, const Price price,
                                 const Quantity quantity) noexcept
    {
        const std::uint32_t place = placeOf(id);
        if (place == NO_ORDER)
        {
            return Result::UNKNOWN;
        }
        if (quantity == 0)
        {
            return Result::QUANTITY;
        }
        if (newId != id && m_store->find(newId) != NO_ORDER)
        {
            return Result::DUPLICATE;
        }
        const Side side = (*m_store)[place].side;
        take(place);
        if (newId != id)
        {
            m_store->renumber(place, newId);
        }
        put(place, side, price, quantity);
        return Result::OK;
    }

    /** Removes all orders of this book. */
    void clear() noexcept
    {
        if constexpr (DETAIL == Detail::BY_ORDER)
        {
            for (const Side side : { Side::BID, Side::ASK })
            {
                const Levels& levels = this->levels(side);
                for (std::size_t depth = 0; depth < levels.size(); ++depth)
                {
                    removeFrom(levels[depth].first);
                }
            }
        }
        else
        {
            removeFrom(m_first);
            m_first = NO_ORDER;
        }
        this->levels(Side::BID).clear();
        this->levels(Side::ASK).clear();
        this->changed(0);
    }

    /** @return the order, until the next change, or nullptr if this book does not have it */
    [[nodiscard]] const Order* find(const OrderId id) const
    {
        const std::uint32_t place = placeOf(id);
        return place == NO_ORDER ? nullptr : &(*m_store)[place];
    }

    /** @return the quantity of the orders before this one at its price, which are gone through one by one */
    [[nodiscard]] Quantity quantityAhead(const Order& order) const
        requires(DETAIL == Detail::BY_ORDER)
    {
        Quantity sum = 0;
        for (std::uint32_t place = order.previous; place != NO_ORDER; place = (*m_store)[place].previous)
        {
            sum += (*m_store)[place].quantity;
        }
        return sum;
    }

    /** Calls visit with each order of a level of this book, the first in priority first. */
    template<typename Visit>
        requires(DETAIL == Detail::BY_ORDER)
    void forEachOrder(const Level& level, Visit&& visit) const
    {
        for (std::uint32_t place = level.first; place != NO_ORDER; place = (*m_store)[place].next)
        {
            visit(static_cast<const Order&>((*m_store)[place]));
        }
    }

  private:
    [[nodiscard]] std::uint32_t placeOf(const OrderId id) const
    {
        const std::uint32_t place = m_store->find(id);
        return place != NO_ORDER && (*m_store)[place].book == m_number ? place : NO_ORDER;
    }

    /** Removes an order and those linked after it from the store. */
    void removeFrom(std::uint32_t place)
    {
        while (place != NO_ORDER)
        {
            const std::uint32_t next = (*m_store)[place].next;
            m_store->remove(place);
            place = next;
        }
    }

    /** Without the links by price, all orders of the book are linked, so that clear finds them. */
    void link(const std::uint32_t place)
    {
        if constexpr (DETAIL == Detail::BY_LEVEL)
        {
            Order& order = (*m_store)[place];
            order.previous = NO_ORDER;
            order.next = m_first;
            if (m_first != NO_ORDER)
            {
                (*m_store)[m_first].previous = place;
            }
            m_first = place;
        }
    }

    void unlink(const std::uint32_t place)
    {
        if constexpr (DETAIL == Detail::BY_LEVEL)
        {
            const Order& order = (*m_store)[place];
            (order.previous == NO_ORDER ? m_first : (*m_store)[order.previous].next) = order.next;
            if (order.next != NO_ORDER)
            {
                (*m_store)[order.next].previous = order.previous;
            }
        }
    }

    void put(const std::uint32_t place, const Side side, const Price price, const Quantity quantity)
    {
        Order& order = (*m_store)[place];
        order.side = side;
        order.price = price;
        order.quantity = quantity;
        order.book = m_number;
        const LevelPlace at = this->levels(side).findOrAdd(price);
        at.level->quantity += quantity;
        ++at.level->orders;
        if constexpr (DETAIL == Detail::BY_ORDER)
        {
            order.previous = at.level->last;
            order.next = NO_ORDER;
            (at.level->last == NO_ORDER ? at.level->first : (*m_store)[at.level->last].next) = place;
            at.level->last = place;
        }
        this->changed(at.depth);
    }

    /** Takes an order out of its level, but not out of the store. */
    void take(const std::uint32_t place)
    {
        const Order& order = (*m_store)[place];
        Levels& levels = this->levels(order.side);
        const LevelPlace at = levels.find(order.price);
        assert(at.level != nullptr);
        this->changed(at.depth);
        if (--at.level->orders == 0)
        {
            levels.remove(at);
            return;
        }
        at.level->quantity -= order.quantity;
        if constexpr (DETAIL == Detail::BY_ORDER)
        {
            (order.previous == NO_ORDER ? at.level->first : (*m_store)[order.previous].next) = order.next;
            (order.next == NO_ORDER ? at.level->last : (*m_store)[order.next].previous) = order.previous;
        }
    }

    OrderStore* m_store;
    std::uint32_t m_number;
    std::uint32_t m_first = NO_ORDER; // of all its orders, only with Detail::BY_LEVEL
};

}
