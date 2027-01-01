// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "org/limitless/orderbook/Types.hpp"

namespace org::limitless::orderbook {

struct Order
{
    OrderId id = 0;
    Price price = 0;
    Quantity quantity = 0; // what remains
    std::uint32_t book = 0;
    // The orders before and after it: at the same price with Detail::BY_ORDER, or else of the same book in no order.
    std::uint32_t previous = NO_ORDER;
    std::uint32_t next = NO_ORDER;
    Side side = Side::BID;
};

/**
 * The orders of any number of books on one thread, found by their numbers. The numbers must differ between all books
 * that share a store. If they are unique only within an instrument, give each book its own.
 *
 * Everything is allocated when this is made. An order keeps its place until it is removed.
 */
class OrderStore
{
  public:
    /** @throws std::invalid_argument for no orders, or more than 2^30 */
    explicit OrderStore(const std::uint32_t capacity) :
      m_orders(checked(capacity)),
      m_slots(std::bit_ceil(std::size_t{ capacity } * 2)),
      m_shift(64 - std::countr_zero(m_slots.size()))
    {
        for (std::uint32_t place = 0; place + 1 < capacity; ++place)
        {
            m_orders[place].next = place + 1; // the free places are linked
        }
    }

    OrderStore(const OrderStore&) = delete;
    OrderStore& operator=(const OrderStore&) = delete;

    [[nodiscard]] std::uint32_t size() const
    {
        return m_size;
    }

    [[nodiscard]] std::uint32_t capacity() const
    {
        return static_cast<std::uint32_t>(m_orders.size());
    }

    [[nodiscard]] Order& operator[](const std::uint32_t place)
    {
        return m_orders[place];
    }

    [[nodiscard]] const Order& operator[](const std::uint32_t place) const
    {
        return m_orders[place];
    }

    /** @return its place, or NO_ORDER */
    [[nodiscard]] std::uint32_t find(const OrderId id) const
    {
        return m_slots[slotOf(id)].place;
    }

    /** Makes room for an order, of which only the number is set. The place is set if the result is OK. */
    [[nodiscard]] Result add(const OrderId id, std::uint32_t& place)
    {
        Slot& slot = m_slots[slotOf(id)];
        if (slot.place != NO_ORDER)
        {
            return Result::DUPLICATE;
        }
        if (m_free == NO_ORDER)
        {
            return Result::FULL;
        }
        place = m_free;
        Order& order = m_orders[place];
        m_free = order.next;
        order.id = id;
        order.next = NO_ORDER;
        slot = { id, place };
        ++m_size;
        return Result::OK;
    }

    /** The place must have an order. */
    void remove(const std::uint32_t place)
    {
        removeSlot(place);
        m_orders[place].book = 0;
        m_orders[place].next = m_free;
        m_free = place;
        --m_size;
    }

    /** Gives an order another number, which no order may have. It keeps its place and everything else. */
    void renumber(const std::uint32_t place, const OrderId id)
    {
        removeSlot(place);
        Slot& slot = m_slots[slotOf(id)];
        assert(slot.place == NO_ORDER);
        slot = { id, place };
        m_orders[place].id = id;
    }

    /** Numbers the books, from 1. */
    [[nodiscard]] std::uint32_t nextBook()
    {
        return ++m_books;
    }

  private:
    struct Slot
    {
        OrderId id = 0;
        std::uint32_t place = NO_ORDER;
    };

    void removeSlot(const std::uint32_t place)
    {
        std::size_t hole = slotOf(m_orders[place].id);
        assert(m_slots[hole].place == place);
        // Moves later ones back over the hole, unless that would be before where the search for them starts.
        for (std::size_t i = after(hole); m_slots[i].place != NO_ORDER; i = after(i))
        {
            if (((i - home(m_slots[i].id)) & mask()) >= ((i - hole) & mask()))
            {
                m_slots[hole] = m_slots[i];
                hole = i;
            }
        }
        m_slots[hole] = {};
    }

    static std::uint32_t checked(const std::uint32_t capacity)
    {
        if (capacity == 0 || capacity > 1u << 30)
        {
            throw std::invalid_argument("the capacity must be from 1 to 2^30 orders");
        }
        return capacity;
    }

    [[nodiscard]] std::size_t mask() const
    {
        return m_slots.size() - 1;
    }

    /** Spreads the numbers, also those that are all multiples of something or have parts with a meaning. */
    [[nodiscard]] std::size_t home(const OrderId id) const
    {
        std::uint64_t hash = (id ^ id >> 32) * 0x9E3779B97F4A7C15ull;
        hash = (hash ^ hash >> 32) * 0xBF58476D1CE4E5B9ull;
        return static_cast<std::size_t>(hash >> m_shift);
    }

    [[nodiscard]] std::size_t after(const std::size_t slot) const
    {
        return (slot + 1) & mask();
    }

    /** Where the order is, or else the empty slot where it would be. At most half of the slots are used. */
    [[nodiscard]] std::size_t slotOf(const OrderId id) const
    {
        std::size_t slot = home(id);
        while (m_slots[slot].place != NO_ORDER && m_slots[slot].id != id)
        {
            slot = after(slot);
        }
        return slot;
    }

    std::vector<Order> m_orders;
    std::vector<Slot> m_slots;
    int m_shift;
    std::uint32_t m_free = 0;
    std::uint32_t m_size = 0;
    std::uint32_t m_books = 0;
};

}
