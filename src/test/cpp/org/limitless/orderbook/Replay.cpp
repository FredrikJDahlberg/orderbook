// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

// Makes the books of a day of Nasdaq TotalView-ITCH 5.0, read from standard input.
//
//   gunzip -c day.gz | orderbook_replay check [part parts]    compares them with the reference books
//   gunzip -c day.gz | orderbook_replay time books [group]    measures them from 09:30, in groups of 1 or more messages
//   gunzip -c day.gz | orderbook_replay depth                 how far from the best price the changes are
//   gunzip -c day.gz | orderbook_replay digest books          a number for the book after each message, which must be
//                                                             the same as from the Java version; not tree or none
//
// The books are by_level, by_order, tree or none: see OtherLevels.hpp for the last two.
// A time is that of a group divided by its size, so a slow message is spread over its group.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <time.h>
#include <vector>

#include "org/limitless/orderbook/OrderBook.hpp"
#include "org/limitless/orderbook/OtherLevels.hpp"
#include "org/limitless/orderbook/ReferenceBook.hpp"

namespace {

using namespace org::limitless::orderbook;

constexpr std::uint32_t ORDERS = 1u << 22;
constexpr std::size_t BOOKS = 65'536;
constexpr std::uint64_t OPEN = 34'200'000'000'000;

struct Message
{
    std::uint64_t time;
    OrderId id;
    OrderId newId;
    Price price;
    Quantity quantity;
    std::uint16_t book;
    char type; // Add, Reduce, Delete or rePlace
    Side side;
};

std::uint64_t bigEndian(const unsigned char* const bytes, const int count)
{
    std::uint64_t value = 0;
    for (int i = 0; i < count; ++i)
    {
        value = value << 8 | bytes[i];
    }
    return value;
}

/** Reads the messages that change a book. Returns false at the end, or where the file was cut off. */
bool read(Message& message)
{
    unsigned char m[65'536];
    while (std::fread(m, 1, 2, stdin) == 2)
    {
        const std::size_t length = bigEndian(m, 2);
        if (length == 0 || std::fread(m, 1, length, stdin) != length)
        {
            return false;
        }
        message = { .time = bigEndian(m + 5, 6),
                    .id = bigEndian(m + 11, 8),
                    .newId = 0,
                    .price = 0,
                    .quantity = 0,
                    .book = static_cast<std::uint16_t>(bigEndian(m + 1, 2)),
                    .type = 0,
                    .side = Side::BID };
        switch (m[0])
        {
            case 'A':
            case 'F':
                message.type = 'A';
                message.side = m[19] == 'B' ? Side::BID : Side::ASK;
                message.quantity = bigEndian(m + 20, 4);
                message.price = static_cast<Price>(bigEndian(m + 32, 4));
                return true;
            case 'E':
            case 'C':
            case 'X':
                message.type = 'R';
                message.quantity = bigEndian(m + 19, 4);
                return true;
            case 'D':
                message.type = 'D';
                return true;
            case 'U':
                message.type = 'P';
                message.newId = bigEndian(m + 19, 8);
                message.quantity = bigEndian(m + 27, 4);
                message.price = static_cast<Price>(bigEndian(m + 31, 4));
                return true;
            default:
                break;
        }
    }
    return false;
}

template<typename Book>
Result apply(Book& book, const Message& message)
{
    switch (message.type)
    {
        case 'A':
            return book.add(message.id, message.side, message.price, message.quantity);
        case 'R':
            return book.reduce(message.id, message.quantity);
        case 'D':
            return book.remove(message.id);
        default:
            return book.replace(message.id, message.newId, message.price, message.quantity);
    }
}

template<typename Book>
std::vector<Book> makeBooks(OrderStore& store)
{
    std::vector<Book> books;
    books.reserve(BOOKS);
    for (std::size_t i = 0; i < BOOKS; ++i)
    {
        books.emplace_back(store, 16);
    }
    return books;
}

struct ReferenceBook
{
    ReferenceBooks& books;
    std::size_t number;

    Result add(const OrderId id, const Side side, const Price price, const Quantity quantity)
    {
        return books.add(number, id, side, price, quantity);
    }
    Result reduce(const OrderId id, const Quantity quantity)
    {
        return books.reduce(number, id, quantity);
    }
    Result remove(const OrderId id)
    {
        return books.remove(number, id);
    }
    Result replace(const OrderId id, const OrderId newId, const Price price, const Quantity quantity)
    {
        return books.replace(number, id, newId, price, quantity);
    }
};

int check(const std::size_t part, const std::size_t parts)
{
    OrderStore levelStore(ORDERS);
    OrderStore orderStore(ORDERS);
    auto byLevel = makeBooks<OrderBook<>>(levelStore);
    auto byOrder = makeBooks<OrderBook<Detail::BY_ORDER>>(orderStore);
    ReferenceBooks reference(BOOKS, ORDERS);
    std::uint64_t count = 0;
    std::uint64_t refused = 0;
    const auto isAllSame = [&] {
        for (std::size_t i = part; i < BOOKS; i += parts)
        {
            if (!isSame(byLevel[i], reference, i) || !isSame(byOrder[i], reference, i))
            {
                std::printf("book %zu differs after %llu messages\n", i, static_cast<unsigned long long>(count));
                return false;
            }
        }
        return true;
    };
    for (Message message{}; read(message);)
    {
        if (message.book % parts != part)
        {
            continue;
        }
        ++count;
        ReferenceBook expected{ reference, message.book };
        const Result result = apply(expected, message);
        refused += result != Result::OK;
        if (apply(byLevel[message.book], message) != result || apply(byOrder[message.book], message) != result ||
            !isSame(byLevel[message.book], reference, message.book, 1) ||
            !isSame(byOrder[message.book], reference, message.book, 1))
        {
            std::printf("book %u differs at message %llu\n", message.book, static_cast<unsigned long long>(count));
            return 1;
        }
        if (count % 5'000'000 == 0 && !isAllSame())
        {
            return 1;
        }
    }
    if (count == 0 || !isAllSame())
    {
        return 1;
    }
    std::printf("part %zu of %zu: %llu messages, %llu refused, %u orders left: all the same\n", part, parts,
                static_cast<unsigned long long>(count), static_cast<unsigned long long>(refused), orderStore.size());
    return 0;
}

std::uint64_t now()
{
#ifdef __APPLE__
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
#else
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<std::uint64_t>(t.tv_sec) * 1'000'000'000 + static_cast<std::uint64_t>(t.tv_nsec);
#endif
}

/** Counts values, exactly below a limit. */
class Histogram
{
  public:
    void add(const std::uint64_t value)
    {
        ++m_counts[std::min<std::uint64_t>(value, m_counts.size() - 1)];
        ++m_total;
    }

    [[nodiscard]] std::uint64_t at(const double share) const
    {
        const auto rank = static_cast<std::uint64_t>(share * static_cast<double>(m_total - 1));
        std::uint64_t sum = 0;
        std::size_t value = 0;
        while ((sum += m_counts[value]) <= rank)
        {
            ++value;
        }
        return value;
    }

    [[nodiscard]] std::uint64_t total() const
    {
        return m_total;
    }

  private:
    std::vector<std::uint64_t> m_counts = std::vector<std::uint64_t>(10'000'000);
    std::uint64_t m_total = 0;
};

template<typename Book>
int measure(const char* const name, const std::size_t group)
{
    OrderStore store(ORDERS);
    auto books = makeBooks<Book>(store);
    std::vector<Message> messages(1u << 16);
    Histogram times;
    std::uint64_t refused = 0;
    std::uint64_t changed = 0;
    for (std::size_t size = messages.size(); size == messages.size();)
    {
        size = 0;
        while (size < messages.size() && read(messages[size]))
        {
            ++size;
        }
        const bool isMeasured = messages[0].time >= OPEN;
        for (std::size_t i = 0; i + group <= size; i += group)
        {
            const std::uint64_t start = now();
            for (std::size_t j = i; j < i + group; ++j)
            {
                Book& book = books[messages[j].book];
                refused += apply(book, messages[j]) != Result::OK;
                changed += book.endOfEvent();
            }
            const std::uint64_t time = now() - start;
            if (isMeasured)
            {
                times.add(time);
            }
        }
    }
    asm volatile("" : : "r"(changed));
    if (times.total() == 0)
    {
        return 1;
    }
    const auto each = [&](const double share) {
        return static_cast<double>(times.at(share)) / static_cast<double>(group);
    };
    std::printf("%-10s groups of %2zu: p50 %6.1f  p99 %6.1f  p99.9 %7.1f ns per message; %llu groups, %llu refused\n",
                name, group, each(0.5), each(0.99), each(0.999), static_cast<unsigned long long>(times.total()),
                static_cast<unsigned long long>(refused));
    return refused == 0 ? 0 : 1;
}

class Digest
{
  public:
    void mix(const std::uint64_t value)
    {
        m_value = (m_value ^ value) * 0x9E3779B97F4A7C15ull;
        m_value ^= m_value >> 32;
    }

    template<typename Book>
    void mix(const Book& book, const std::size_t most, const bool withOrders)
    {
        for (const Side side : { Side::BID, Side::ASK })
        {
            mix(book.depth(side));
            for (std::size_t depth = 0; depth < std::min(most, book.depth(side)); ++depth)
            {
                const Level& level = *book.level(side, depth);
                mix(static_cast<std::uint64_t>(level.price));
                mix(level.quantity);
                mix(level.orders);
                if constexpr (requires { book.forEachOrder(level, [](const Order&) {}); })
                {
                    if (withOrders)
                    {
                        book.forEachOrder(level, [&](const Order& order) {
                            mix(order.id);
                            mix(order.quantity);
                        });
                    }
                }
            }
        }
    }

    [[nodiscard]] unsigned long long value() const
    {
        return m_value;
    }

  private:
    std::uint64_t m_value = 0;
};

template<typename Book>
int digest()
{
    OrderStore store(ORDERS);
    auto books = makeBooks<Book>(store);
    Digest digest;
    unsigned long long count = 0;
    unsigned long long refused = 0;
    for (Message message{}; read(message);)
    {
        Book& book = books[message.book];
        const Result result = apply(book, message);
        refused += result != Result::OK;
        digest.mix(static_cast<std::uint64_t>(result));
        digest.mix(book.endOfEvent());
        digest.mix(book, 3, false);
        if (++count % 20'000'000 == 0)
        {
            std::printf("%llu %016llx\n", count, digest.value());
        }
    }
    for (const Book& book : books)
    {
        digest.mix(book, UNCHANGED, true);
    }
    std::printf("%llu messages, %llu refused, %u orders left: %016llx\n", count, refused, store.size(), digest.value());
    return 0;
}

int depth()
{
    OrderStore store(ORDERS);
    auto books = makeBooks<OrderBook<>>(store);
    Histogram changes;
    Histogram sizes;
    for (Message message{}; read(message);)
    {
        OrderBook<>& book = books[message.book];
        if (apply(book, message) != Result::OK)
        {
            return 1;
        }
        const std::size_t changed = book.endOfEvent();
        if (message.time >= OPEN)
        {
            changes.add(changed);
            sizes.add(std::max(book.depth(Side::BID), book.depth(Side::ASK)));
        }
    }
    for (const auto& [name, values] : { std::pair("levels that are better than the changed one", &changes),
                                        std::pair("levels on the larger side of the book", &sizes) })
    {
        std::printf("%-44s", name);
        for (const double share : { 0.5, 0.75, 0.9, 0.99, 0.999, 0.9999, 1.0 })
        {
            std::printf("  p%g %llu", 100 * share, static_cast<unsigned long long>(values->at(share)));
        }
        std::printf("\n");
    }
    return 0;
}

}

int main(const int argc, const char* const* const argv)
{
    std::setvbuf(stdin, nullptr, _IOFBF, 1 << 22);
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "check" && (argc == 2 || argc == 4))
    {
        const std::size_t part = argc == 4 ? std::strtoul(argv[2], nullptr, 10) : 0;
        const std::size_t parts = argc == 4 ? std::strtoul(argv[3], nullptr, 10) : 1;
        if (part < parts)
        {
            return check(part, parts);
        }
    }
    if (mode == "depth" && argc == 2)
    {
        return depth();
    }
    if (mode == "digest" && argc == 3)
    {
        const std::string books = argv[2];
        if (books == "by_level")
        {
            return digest<OrderBook<>>();
        }
        if (books == "by_order")
        {
            return digest<OrderBook<Detail::BY_ORDER>>();
        }
    }
    if (mode == "time" && (argc == 3 || argc == 4))
    {
        const std::string books = argv[2];
        const std::size_t group = argc == 4 ? std::strtoul(argv[3], nullptr, 10) : 16;
        if (group > 0 && group <= 1'000)
        {
            if (books == "by_level")
            {
                return measure<OrderBook<>>("by_level", group);
            }
            if (books == "by_order")
            {
                return measure<OrderBook<Detail::BY_ORDER>>("by_order", group);
            }
            if (books == "tree")
            {
                return measure<OrderBook<Detail::BY_LEVEL, MapLevels>>("tree", group);
            }
            if (books == "none")
            {
                return measure<OrderBook<Detail::BY_LEVEL, NoLevels>>("none", group);
            }
        }
    }
    std::fprintf(stderr, "see the start of Replay.cpp for the arguments\n");
    return 2;
}
