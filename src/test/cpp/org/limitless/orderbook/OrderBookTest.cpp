// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "org/limitless/orderbook/LevelBook.hpp"
#include "org/limitless/orderbook/OrderBook.hpp"
#include "org/limitless/orderbook/OtherLevels.hpp"
#include "org/limitless/orderbook/ReferenceBook.hpp"

namespace org::limitless::orderbook {
namespace {

using ByOrder = OrderBook<Detail::BY_ORDER>;

TEST(OrderBook, KeepsTheBestFirst)
{
    OrderStore store(10);
    OrderBook<> book(store);
    EXPECT_EQ(book.best(Side::BID), nullptr);
    EXPECT_EQ(book.add(1, Side::BID, 100, 10), Result::OK);
    EXPECT_EQ(book.add(2, Side::BID, 101, 20), Result::OK);
    EXPECT_EQ(book.add(3, Side::BID, 100, 5), Result::OK);
    EXPECT_EQ(book.add(4, Side::ASK, 103, 7), Result::OK);
    EXPECT_EQ(book.add(5, Side::ASK, 102, 8), Result::OK);
    EXPECT_EQ(book.best(Side::BID)->price, 101);
    EXPECT_EQ(book.best(Side::ASK)->price, 102);
    ASSERT_EQ(book.depth(Side::BID), 2u);
    EXPECT_EQ(book.level(Side::BID, 1)->price, 100);
    EXPECT_EQ(book.level(Side::BID, 1)->quantity, 15u);
    EXPECT_EQ(book.level(Side::BID, 1)->orders, 2u);
    EXPECT_EQ(book.level(Side::BID, 2), nullptr);
}

TEST(OrderBook, ReducesWhatRemains)
{
    OrderStore store(10);
    OrderBook<> book(store);
    ASSERT_EQ(book.add(1, Side::ASK, 100, 10), Result::OK);
    EXPECT_EQ(book.reduce(1, 4), Result::OK);
    EXPECT_EQ(book.find(1)->quantity, 6u);
    EXPECT_EQ(book.best(Side::ASK)->quantity, 6u);
    EXPECT_EQ(book.reduce(1, 7), Result::QUANTITY);
    EXPECT_EQ(book.reduce(1, 0), Result::QUANTITY);
    EXPECT_EQ(book.best(Side::ASK)->quantity, 6u);
    EXPECT_EQ(book.reduce(1, 6), Result::OK);
    EXPECT_EQ(book.best(Side::ASK), nullptr);
    EXPECT_EQ(book.reduce(1, 1), Result::UNKNOWN);
    EXPECT_EQ(store.size(), 0u);
}

TEST(OrderBook, KnowsWhatIsAhead)
{
    OrderStore store(10);
    ByOrder book(store);
    ASSERT_EQ(book.add(1, Side::BID, 100, 10), Result::OK);
    ASSERT_EQ(book.add(2, Side::BID, 100, 20), Result::OK);
    ASSERT_EQ(book.add(3, Side::BID, 100, 30), Result::OK);
    EXPECT_EQ(book.quantityAhead(*book.find(3)), 30u);
    ASSERT_EQ(book.reduce(1, 5), Result::OK);
    EXPECT_EQ(book.quantityAhead(*book.find(3)), 25u);
    ASSERT_EQ(book.replace(1, 1, 100, 5), Result::OK); // loses its priority, also with the same number
    EXPECT_EQ(book.quantityAhead(*book.find(1)), 50u);
    EXPECT_EQ(book.quantityAhead(*book.find(2)), 0u);
}

TEST(OrderBook, RefusesWhatIsWrongAndKeepsTheRest)
{
    OrderStore store(2);
    OrderBook<> book(store);
    OrderBook<> other(store);
    EXPECT_EQ(book.add(1, Side::BID, 100, 0), Result::QUANTITY);
    ASSERT_EQ(book.add(1, Side::BID, 100, 10), Result::OK);
    EXPECT_EQ(book.add(1, Side::BID, 101, 10), Result::DUPLICATE);
    EXPECT_EQ(other.remove(1), Result::UNKNOWN);
    EXPECT_EQ(other.find(1), nullptr);
    ASSERT_EQ(other.add(2, Side::BID, 100, 10), Result::OK);
    EXPECT_EQ(book.add(3, Side::BID, 100, 10), Result::FULL);
    EXPECT_EQ(book.replace(1, 2, 100, 10), Result::DUPLICATE);
    EXPECT_EQ(book.replace(1, 3, 100, 0), Result::QUANTITY);
    EXPECT_EQ(book.replace(1, 3, 99, 1), Result::OK); // also when the store is full
    EXPECT_EQ(book.best(Side::BID)->price, 99);
    EXPECT_EQ(other.best(Side::BID)->quantity, 10u);
}

TEST(OrderBook, IsNotReadUntilItIsValid)
{
    OrderStore store(2);
    OrderBook<> book(store);
    ASSERT_EQ(book.add(1, Side::BID, 100, 10), Result::OK);
    EXPECT_EQ(book.endOfEvent(), 0u);
    EXPECT_EQ(book.endOfEvent(), UNCHANGED);
    book.setValid(false);
    EXPECT_EQ(book.endOfEvent(), 0u); // the readers must know
    EXPECT_EQ(book.best(Side::BID), nullptr);
    book.clear();
    ASSERT_EQ(book.add(2, Side::BID, 99, 10), Result::OK);
    EXPECT_EQ(book.best(Side::BID), nullptr);
    book.setValid(true);
    EXPECT_EQ(book.best(Side::BID)->price, 99);
}

TEST(OrderBook, ClearsOnlyItsOwn)
{
    OrderStore store(6);
    OrderBook<> book(store);
    OrderBook<> other(store);
    for (OrderId id = 1; id <= 6; ++id)
    {
        ASSERT_EQ((id % 2 == 0 ? book : other).add(id, id < 4 ? Side::BID : Side::ASK, 100, 10), Result::OK);
    }
    ASSERT_EQ(book.remove(4), Result::OK); // from the middle
    ASSERT_EQ(book.replace(2, 20, 99, 5), Result::OK);
    book.clear();
    EXPECT_EQ(store.size(), 3u);
    EXPECT_EQ(book.find(20), nullptr);
    EXPECT_EQ(book.find(6), nullptr);
    EXPECT_EQ(book.depth(Side::BID) + book.depth(Side::ASK), 0u);
    ASSERT_NE(other.find(3), nullptr);
    EXPECT_EQ(other.best(Side::BID)->orders, 2u);
    ASSERT_EQ(book.add(2, Side::BID, 98, 1), Result::OK); // it can be used again
    book.clear();
    other.clear();
    EXPECT_EQ(store.size(), 0u);
}

TEST(OrderStore, HasRoomForSomething)
{
    EXPECT_THROW(OrderStore(0), std::invalid_argument);
    EXPECT_THROW(OrderStore((1u << 30) + 1), std::invalid_argument);
}

TEST(LevelBook, SetsLevels)
{
    LevelBook<> book;
    book.set(Side::ASK, 100, 10, 2);
    book.set(Side::ASK, 101, 20);
    EXPECT_EQ(book.endOfEvent(), 0u);
    book.set(Side::ASK, 101, 25);
    EXPECT_EQ(book.endOfEvent(), 1u);
    EXPECT_EQ(book.level(Side::ASK, 1)->quantity, 25u);
    book.set(Side::ASK, 102, 0); // there is none
    EXPECT_EQ(book.endOfEvent(), UNCHANGED);
    book.set(Side::ASK, 100, 0);
    EXPECT_EQ(book.best(Side::ASK)->price, 101);
    book.clear();
    EXPECT_EQ(book.best(Side::ASK), nullptr);
}

/** The best levels, to see what a change changed. */
std::vector<std::pair<Price, Quantity>> top(const ReferenceBooks& reference, const std::size_t book, const Side side)
{
    std::vector<std::pair<Price, Quantity>> levels;
    for (const auto& [key, queue] : reference.levels(book, side))
    {
        Quantity quantity = 0;
        for (const auto& entry : queue)
        {
            quantity += entry.quantity;
        }
        levels.emplace_back(key, quantity);
    }
    return levels;
}

std::size_t firstDifference(const std::vector<std::pair<Price, Quantity>>& a,
                            const std::vector<std::pair<Price, Quantity>>& b)
{
    const auto [atA, atB] = std::mismatch(a.begin(), a.end(), b.begin(), b.end());
    return atA == a.end() && atB == b.end() ? UNCHANGED : static_cast<std::size_t>(atA - a.begin());
}

/** Makes random changes, also ones that must be refused, and compares everything after each. */
template<typename Book>
void compare(const std::uint32_t seed, const std::uint32_t capacity, const Price prices, const int changes,
             const bool isDepthKnown = true)
{
    constexpr std::size_t BOOKS = 3;
    std::mt19937 random(seed);
    const auto below = [&](const std::uint64_t n) { return random() % n; };
    OrderStore store(capacity);
    std::vector<Book> books;
    for (std::size_t i = 0; i < BOOKS; ++i)
    {
        books.emplace_back(store, 2); // so that they must grow
    }
    ReferenceBooks reference(BOOKS, capacity);
    std::vector<std::vector<OrderId>> added(BOOKS); // some of them are gone
    int refused = 0;
    for (int i = 0; i < changes; ++i)
    {
        const std::size_t number = below(BOOKS);
        Book& book = books[number];
        const std::uint64_t kind = below(10'000);
        const bool isAdded =
            kind < (static_cast<std::uint32_t>(i) / capacity % 2 == 0 ? 5'500u : 1'000u); // fills up, and then empties
        auto& ids = added[number];
        const OrderId newId = below(capacity * 3 / 2) << below(2) * 40;
        OrderId id = newId;
        while (!isAdded && !ids.empty() && below(20) != 0)
        {
            const std::size_t at = below(ids.size());
            id = ids[at];
            if (reference.quantityOf(id) != 0)
            {
                break;
            }
            ids[at] = ids.back();
            ids.pop_back();
        }
        const Price price = static_cast<Price>(below(static_cast<std::uint64_t>(prices))) - prices / 4;
        const Quantity quantity = below(12) == 0 ? 0 : 1 + below(5);
        const Side side = below(2) == 0 ? Side::BID : Side::ASK;
        const auto bids = top(reference, number, Side::BID);
        const auto asks = top(reference, number, Side::ASK);
        Result result{};
        Result expected{};
        if (kind < 10)
        {
            book.clear();
            reference.clear(number);
        }
        else if (isAdded)
        {
            ids.push_back(id);
            result = book.add(id, side, price, quantity);
            expected = reference.add(number, id, side, price, quantity);
        }
        else if (kind >= 9'000)
        {
            result = book.reduce(id, quantity);
            expected = reference.reduce(number, id, quantity);
        }
        else if (kind >= 6'000)
        {
            result = book.remove(id);
            expected = reference.remove(number, id);
        }
        else
        {
            const OrderId other = below(5) == 0 ? id : newId;
            ids.push_back(other);
            result = book.replace(id, other, price, quantity);
            expected = reference.replace(number, id, other, price, quantity);
        }
        refused += result != Result::OK;
        ASSERT_EQ(result, expected) << "change " << i << " with seed " << seed;
        ASSERT_EQ(store.size(), reference.size());
        for (std::size_t other = 0; other < BOOKS; ++other)
        {
            ASSERT_TRUE(isSame(books[other], reference, other)) << "change " << i << " with seed " << seed;
        }
        const std::size_t changed = book.endOfEvent();
        if (result != Result::OK)
        {
            ASSERT_EQ(changed, UNCHANGED);
        }
        if (isDepthKnown && kind >= 10)
        {
            const std::size_t first = std::min(firstDifference(bids, top(reference, number, Side::BID)),
                                               firstDifference(asks, top(reference, number, Side::ASK)));
            ASSERT_TRUE(first == UNCHANGED || first == changed) << "change " << i << " with seed " << seed;
        }
    }
    EXPECT_GT(refused, changes / 20);
    EXPECT_GT(changes - refused, changes / 4);
}

TEST(OrderBook, IsTheSameAsTheReference)
{
    for (std::uint32_t seed = 1; seed <= 5; ++seed)
    {
        compare<OrderBook<>>(seed, 60, 12, 20'000);
        compare<ByOrder>(seed, 60, 12, 20'000);
    }
}

TEST(OrderBook, IsTheSameWithManyLevels)
{
    for (std::uint32_t seed = 11; seed <= 12; ++seed)
    {
        compare<OrderBook<>>(seed, 600, 1'000, 10'000);
        compare<ByOrder>(seed, 600, 1'000, 10'000);
    }
}

TEST(OrderBook, IsTheSameWithLevelsInATree)
{
    compare<OrderBook<Detail::BY_ORDER, MapLevels>>(21, 60, 12, 20'000, false);
}

}
}
