# orderbook

[![ci](https://github.com/FredrikJDahlberg/orderbook/actions/workflows/ci.yml/badge.svg)](https://github.com/FredrikJDahlberg/orderbook/actions/workflows/ci.yml)

Follows the order books of a market, for one or many instruments. It matches nothing: it shows what a feed says. There
are two versions that do the same: a header-only C++20 library without dependencies, and one for [Java 21](#java).

```cpp
OrderStore store(1'000'000); // room for the live orders of all books that share it
OrderBook<> ericsson(store);

if (ericsson.add(17, Side::BID, 99'4000, 500) != Result::OK) { /* messages were lost, or there is no room */ }
if (ericsson.reduce(17, 200) != Result::OK) { /* the same */ } // partly executed or cancelled

if (ericsson.endOfEvent() == 0) // the best level of a side may have changed
{
    if (const Level* bid = ericsson.best(Side::BID)) { /* bid->price, bid->quantity, bid->orders */ }
}
```

Prices are integers in whatever unit the feed has. The whole program is [Example.cpp](examples/Example.cpp), and in Java
[Example.java](examples/src/main/java/Example.java).

## Adding it to a project

**CMake**, with a compiler for C++20:

```cmake
include(FetchContent)
FetchContent_Declare(orderbook
        GIT_REPOSITORY https://github.com/FredrikJDahlberg/orderbook.git
        GIT_TAG        main) # better a commit, so that it stays the same
FetchContent_MakeAvailable(orderbook)
target_link_libraries(your_program PRIVATE orderbook::orderbook)
```

**Gradle:** it is not in Maven Central. Clone it beside your project, and build the two together:

```groovy
includeBuild '../orderbook'                      // in settings.gradle
implementation 'org.limitless:orderbook'         // in the dependencies of build.gradle
```

## Which book

| Book | Made from | Keeps |
| --- | --- | --- |
| `OrderBook<>` | orders | the quantity and number of orders at each price |
| `OrderBook<Detail::BY_ORDER>` | orders | also which orders, by priority: `forEachOrder`, `quantityAhead` |
| `LevelBook<>` | price levels | what the feed says of each price |

## What changes a book

| Call | Meaning |
| --- | --- |
| `add` | A new order, last at its price |
| `reduce` | A part or all of it was executed or cancelled; the rest keeps its priority |
| `remove` | What remains is gone |
| `replace` | A new price, quantity and maybe number; it is then last at its price |
| `clear` | All orders are gone |
| `endOfEvent` | The changes that belong together were made, so the book can be read |

A change that cannot be right is refused with a `Result`, and changes nothing. Treat one as a sign that messages were
lost: call `setValid(false)`, `clear()`, apply a snapshot, and then `setValid(true)`. While a book is not valid, it shows
no levels.

## All orders, or only one's own

A book holds the orders that it is given. For one's own orders, make a second `OrderBook` with an `OrderStore` of its own,
as the same order numbers are in both. Which orders are one's own must come with the messages, as a desk or a handling
system set by the system before. Only an addition needs it: give the second book every other message, and it answers
`UNKNOWN` for those of orders that it does not have.

## How it works

- **Price levels:** each side has its prices in a sorted array, the best last, and next to it an array that tells where
  each level is. Most changes are near the best price, so little is moved, and the levels themselves never are. The
  search looks at 16 prices one by one from the best, and then halves the rest.
- **Orders** are in one block of memory, found through a hash table with open addressing. Both are allocated when the
  `OrderStore` is made.
- **Memory** is allocated later only when a side has more levels than ever before.
- **Threads:** a store and its books are for one thread.

`BY_LEVEL` must look through the whole store to `clear` a book. If a market often does that, use `BY_ORDER`, or a store
for each book.

## Latency

Per message, in nanoseconds, for the order messages of all Nasdaq stocks from 09:30 on 12 September 2025. Each includes
finding the order and the book, but not reading the message. On an Apple M1 Pro, whose clock moves in steps of 42 ns. It
has not been measured on Linux.

| | p50 | p99 | p99.9 |
| --- | ---: | ---: | ---: |
| C++ | 125 | 750 to 834 | 1,083 to 1,291 |
| Java 25 | 125 to 166 | 708 to 709 | 3,250 to 3,542 |

[Measurements](docs/measurements.md) has the details, the times near the best price, and other designs that were tried.

## Java

```java
var store = new OrderStore(1_000_000);
var ericsson = new OrderBook(store);  // or new OrderBook(store, Detail.BY_ORDER, 64)
var bid = new Level();                // a flyweight, to be used again and again

if (ericsson.add(17, Side.BID, 99_4000, 500) != Result.OK) { /* the feed or the capacity is wrong */ }
ericsson.reduce(17, 200);

if (ericsson.endOfEvent() == 0 && ericsson.best(Side.BID, bid)) { /* bid.price(), bid.quantity(), bid.orders() */ }
```

- **Memory:** orders and price levels are outside the heap, with the same layout of a level and of an order as in C++. No
  garbage is made, except when a side has more levels than ever before. The JVM limits this memory to the size of the
  heap, unless `-XX:MaxDirectMemorySize` says otherwise.
- **Flyweights:** `Level` and `Order` show what is in that memory, as in SBE. The caller makes them, and the book points
  them at a level or an order. They show it until the book changes, so copy what must be kept.
- **Agrona** is the only dependency, and needs `--add-opens=java.base/jdk.internal.misc=ALL-UNNAMED`. The books read
  memory by its address, which is checked only with `-ea`: run tests with it.
- **Limits:** a store has room for at most 33,554,432 orders. Quantities are signed, and a negative one is refused.

## Building and testing

The C++ library is only headers, so there is nothing to build but its tests. They need CMake 3.22 and GCC 11, Clang 18 or
a recent Apple Clang, and use GoogleTest, which CMake fetches if it is not installed:

```sh
git clone https://github.com/FredrikJDahlberg/orderbook.git
cd orderbook
cmake -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`-DORDERBOOK_SANITIZE=ON` for the first `cmake` makes the tests stop at memory faults and undefined behavior.

The Java library needs JDK 21 or later and Gradle 9. This builds the jar in `build/libs` and runs the tests:

```sh
gradle build
```

The examples are projects of their own:

```sh
cmake -S examples -B build-example -DFETCHCONTENT_SOURCE_DIR_ORDERBOOK="$PWD"
cmake --build build-example && build-example/example
gradle -p examples run
```

The tests make random changes, some of them wrong, to three books that share a store. After each, everything is compared
with a slow and simple book. GitHub runs them on Linux after every push, on x86-64 and arm64, with GCC and Clang and with
Java 21 and 25.

### With a day of Nasdaq messages

`orderbook_replay` does the same with a day of Nasdaq TotalView-ITCH 5.0, and measures the latency:

```sh
gunzip -c day.gz | build/orderbook_replay check
gunzip -c day.gz | build/orderbook_replay time by_level
gunzip -c day.gz | build/orderbook_replay depth
```

To compare the versions, `digest` prints a number for the best three levels after every message and for all levels and
orders at the end. The numbers must be the same:

```sh
gunzip -c day.gz | build/orderbook_replay digest by_order
gunzip -c day.gz | java --add-opens=java.base/jdk.internal.misc=ALL-UNNAMED -Xmx1g \
    -cp "$(gradle -q testClasspath)" org.limitless.orderbook.Replay digest by_order
```

The data is not in this repository.

## License

Apache 2.0, see [LICENSE](LICENSE).
