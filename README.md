# orderbook

Follows the order books of a market, for one or many instruments. It matches nothing: it shows what a feed says. There
are two versions that do the same: a header-only C++20 library without dependencies, and one for [Java 21](#java).

```cpp
#include "org/limitless/orderbook/OrderBook.hpp"

using namespace org::limitless::orderbook;

OrderStore store(1'000'000); // room for the live orders of all books that share it
OrderBook<> ericsson(store);

if (ericsson.add(17, Side::BID, 99'4000, 500) != Result::OK) { /* the feed or the capacity is wrong */ }
(void)ericsson.reduce(17, 200); // partly executed or cancelled

if (ericsson.endOfEvent() == 0) // the best level of a side may have changed
{
    if (const Level* bid = ericsson.best(Side::BID)) { /* bid->price, bid->quantity, bid->orders */ }
}
```

Prices are integers in whatever unit the feed has.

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

Per message, in nanoseconds, for 67 million order messages of all Nasdaq stocks from 09:30 on 12 September 2025. Each
includes finding the order and the book and calling `endOfEvent`, but not reading the message.

| | p50 | p99 | p99.9 |
| --- | ---: | ---: | ---: |
| `BY_LEVEL` | 125 | 750 | 1,083 |
| `BY_ORDER` | 125 | 750 | 1,083 |
| `BY_LEVEL` with a `std::map` of levels | 166 | 1,250 | 1,667 |
| No levels, only the orders | 42 | 333 | 417 |

Measured on an Apple M1 Pro with Apple Clang 21, on macOS without a core of its own. The clock there moves in steps of 42
ns, and reading it is included. In groups of 16 messages, which hides that but also evens out slow ones, the time per
message of `BY_LEVEL` is 141 ns at p50, 307 at p99 and 500 at p99.9.

Half of the changes were at the best price or one level from it, 90 % within 53 levels and 99 % within 1,210. The larger
side of the changed book had 102 levels at p50 and 6,555 at p99.

### Near the best price

The same for the 20 most active instruments alone, 15.6 million messages with those before 09:30, which are not timed.
Here the best bid and ask are also read after each message.

| Changes | Share | p50 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: |
| In the best 10 levels | 66 % | 42 | 208 | 292 |
| Deeper | 34 % | 125 | 541 | 1,125 |

These are the usual values. In 5 of 21 runs, something else on the computer raised p99.9 in the best 10 levels to between
1,700 and 2,900 ns, whatever the levels were kept in.

### Other ways to keep the levels

These were compared with programs that are not in this repository.

- **A circular buffer** of 64 ticks from near the best price, with a bit for each and a sorted array for what is deeper.
  For the 20 instruments it was the same to the clock step in the best 10 levels, and 47 ns instead of 42 at p50 in
  groups of 8. For all instruments it was about 10 % faster there at p99 and p99.9, in one run. It also must know the
  tick size.
- **Levels sorted in place**: the same in the best 10 levels of the 20 instruments, but 959 ns at p99 and 3,125 at p99.9
  for deeper changes.
- **Comparing 16 prices at once**: 2 to 4 % faster at p50 in groups of 16, and nothing consistent beyond.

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

Latency for the same messages as above, on Java 25, in nanoseconds per message. The ranges are of several runs.

| | p50 | p99 | p99.9 |
| --- | ---: | ---: | ---: |
| Java, one at a time | 125 to 166 | 708 to 709 | 3,250 to 3,542 |
| C++, one at a time | 125 | 750 to 834 | 1,083 to 1,291 |
| Java, groups of 16 | 177 to 180 | 370 to 456 | 555 to 844 |
| C++, groups of 16 | 141 to 143 | 307 to 331 | 500 to 604 |

About 2 in 1,000 messages took 2 to 5 µs in Java. It is not known why. It was the same with everything on the heap, and
one run of the same program had six times fewer, so it depends on more than the book. It should be measured again on
Linux with a core of its own.

Also tried, in groups of 16: everything in arrays on the heap, 195 to 198 ns at p50; reading through Agrona's
`UnsafeBuffer` without its checks, 214 to 216; and [fsmp4j](https://github.com/FredrikJDahlberg/fsmp4j) for the orders,
240 to 242.

## Tests

```sh
cmake -B cmake-build-release && cmake --build cmake-build-release && ctest --test-dir cmake-build-release
gradle check
```

Random changes, some of them wrong, are made to three books that share a store. After each, everything is compared with a
slow and simple book. `-DORDERBOOK_SANITIZE=ON` stops at memory faults and undefined behavior.

`orderbook_replay` does the same with a day of Nasdaq TotalView-ITCH 5.0, and takes the times above:

```sh
gunzip -c day.gz | cmake-build-release/orderbook_replay check
gunzip -c day.gz | cmake-build-release/orderbook_replay time by_level
gunzip -c day.gz | cmake-build-release/orderbook_replay depth
```

To compare the versions, `digest` prints a number for the best three levels after every message and for all levels and
orders at the end. The numbers must be the same:

```sh
gunzip -c day.gz | cmake-build-release/orderbook_replay digest by_order
gunzip -c day.gz | java --add-opens=java.base/jdk.internal.misc=ALL-UNNAMED -Xmx1g \
    -cp "$(gradle -q testClasspath)" org.limitless.orderbook.Replay digest by_order
```

The data is not in this repository.

## License

Apache 2.0, see [LICENSE](LICENSE).
