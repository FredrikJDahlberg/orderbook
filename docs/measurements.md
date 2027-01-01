# Measurements

## C++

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

## Near the best price in C++

The same for the 20 most active instruments alone, 15.6 million messages with those before 09:30, which are not timed.
Here the best bid and ask are also read after each message.

| Changes | Share | p50 | p99 | p99.9 |
| --- | ---: | ---: | ---: | ---: |
| In the best 10 levels | 66 % | 42 | 208 | 292 |
| Deeper | 34 % | 125 | 541 | 1,125 |

These are the usual values. In 5 of 21 runs, something else on the computer raised p99.9 in the best 10 levels to between
1,700 and 2,900 ns, whatever the levels were kept in.

## Later changes

The tables are from before two changes to the orders. In groups of 16 messages in C++, on the first 1.3 GB of the same day:

- **Linking the orders of a `BY_LEVEL` book**, so that `clear` need not look through the store: no difference.
- **A stronger hash of the order numbers:** about 8 ns more at p50. Before, numbers that were all multiples of 65,536
  took 50 steps to find in a full store of a million, and now 1.5, as others do.

In Java the two together took 8 to 10 ns more at p50.

## Other ways to keep the levels

These were compared with programs that are not in this repository.

- **A circular buffer** of 64 ticks from near the best price, with a bit for each and a sorted array for what is deeper.
  For the 20 instruments it was the same to the clock step in the best 10 levels, and 47 ns instead of 42 at p50 in
  groups of 8. For all instruments it was about 10 % faster there at p99 and p99.9, in one run. It also must know the
  tick size.
- **Levels sorted in place**: the same in the best 10 levels of the 20 instruments, but 959 ns at p99 and 3,125 at p99.9
  for deeper changes.
- **Comparing 16 prices at once**: 2 to 4 % faster at p50 in groups of 16, and nothing consistent beyond.

## Java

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
