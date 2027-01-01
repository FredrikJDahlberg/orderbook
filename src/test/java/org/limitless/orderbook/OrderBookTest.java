// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

import java.lang.management.BufferPoolMXBean;
import java.lang.management.ManagementFactory;
import java.nio.ByteBuffer;
import java.util.*;

/** Plain checks without a test framework, so that the project needs nothing but Agrona. */
public final class OrderBookTest {
    private static int checks;

    private static void check(boolean ok, String what) {
        checks++;
        if (!ok) throw new AssertionError(what);
    }

    private static void refused(Runnable change) {
        try {
            change.run();
        }
        catch (IllegalArgumentException | IllegalStateException e) {
            checks++;
            return;
        }
        throw new AssertionError("not refused");
    }

    public static void main(String[] args) {
        simple();
        withoutMemory();
        clearsOnlyItsOwn();
        spreadsNumbers();
        levelBook();
        for (int seed = 1; seed <= 5; seed++) {
            for (var detail : Detail.values()) {
                random(seed, detail, 60, 12, 20_000);
                random(seed, detail, 600, 1_000, 5_000);
            }
        }
        allocatesNothing();
        System.out.printf("%,d checks passed%n", checks);
    }

    private static void simple() {
        var store = new OrderStore(3);
        var book = new OrderBook(store, Detail.BY_ORDER, 0);
        var other = new OrderBook(store);
        Level bid = new Level(), ask = new Level();
        var order = new Order();
        check(!book.best(Side.BID, bid), "empty");
        check(book.add(1, Side.BID, 100, 10) == Result.OK, "add");
        check(book.add(2, Side.BID, 100, 20) == Result.OK, "add");
        check(book.add(-3, Side.ASK, 101, 30) == Result.OK, "add");
        check(book.best(Side.BID, bid) && book.best(Side.ASK, ask), "best");
        check(bid.price() == 100 && bid.quantity() == 30 && bid.orders() == 2, "bid");
        check(ask.price() == 101 && ask.quantity() == 30 && ask.orders() == 1, "ask");
        check(!book.level(Side.BID, 1, bid) && !book.level(Side.BID, -1, bid), "no such level");
        check(book.find(2, order) && order.side() == Side.BID && book.quantityAhead(order) == 10, "ahead");
        check(book.find(-3, order) && order.side() == Side.ASK && order.id() == -3, "ask");
        check(book.replace(1, 1, 100, 5) == Result.OK && book.find(1, order) && book.quantityAhead(order) == 20, "last");
        check(book.add(4, Side.BID, 1, 1) == Result.FULL, "full");
        check(book.add(1, Side.BID, 1, 1) == Result.DUPLICATE, "duplicate");
        check(book.add(4, Side.BID, 1, -1) == Result.QUANTITY, "negative");
        check(other.remove(1) == Result.UNKNOWN && !other.find(1, order), "another book's");
        check(book.endOfEvent() == 0 && book.endOfEvent() == BookSides.UNCHANGED, "end of event");
        book.setValid(false);
        check(book.endOfEvent() == 0 && !book.best(Side.BID, bid), "not valid");
        book.setValid(true);
        check(book.best(Side.BID, bid), "valid");
        refused(() -> other.quantityAhead(order));
        refused(() -> other.first(bid, order));
        refused(() -> new OrderStore(0));
        refused(() -> new OrderStore(OrderStore.MAX_CAPACITY + 1));
    }

    /** A change that needs memory when there is none must fail and change nothing. */
    private static void withoutMemory() {
        for (var detail : Detail.values()) {
            var store = new OrderStore(10);
            var book = new OrderBook(store, detail, 2);
            var levelBook = new LevelBook(2);
            var order = new Order();
            var level = new Level();
            check(book.add(1, Side.BID, 100, 10) == Result.OK, "add");
            check(book.add(2, Side.BID, 100, 20) == Result.OK, "add");
            check(book.add(3, Side.BID, 101, 30) == Result.OK, "add");
            levelBook.set(Side.BID, 100, 10, 1);
            levelBook.set(Side.BID, 101, 10, 1);
            book.endOfEvent();
            levelBook.endOfEvent();
            var rest = takeDirectMemory();
            noMemory(() -> book.add(4, Side.BID, 102, 1));
            noMemory(() -> book.replace(1, 4, 102, 1));
            noMemory(() -> levelBook.set(Side.BID, 102, 1, 1));
            check(book.endOfEvent() == BookSides.UNCHANGED && levelBook.endOfEvent() == BookSides.UNCHANGED, "changed");
            check(store.size() == 3 && !book.find(4, order) && book.find(1, order) && order.quantity() == 10, "orders");
            check(book.depth(Side.BID) == 2 && levelBook.depth(Side.BID) == 2, "levels");
            check(book.level(Side.BID, 1, level) && level.quantity() == 30 && level.orders() == 2, "level");
            // These need no more memory.
            check(book.add(4, Side.BID, 101, 1) == Result.OK && book.remove(4) == Result.OK, "same price");
            check(book.replace(3, 4, 102, 1) == Result.OK, "the only one at its price");
            check(book.best(Side.BID, level) && level.price() == 102 && book.depth(Side.BID) == 2, "replaced");
            check(rest.capacity() > 0, "rest");
            rest = null;  // the next allocation collects it
            check(book.add(5, Side.BID, 103, 1) == Result.OK && book.depth(Side.BID) == 3, "memory again");
        }
    }

    private static void noMemory(Runnable change) {
        try {
            change.run();
        }
        catch (OutOfMemoryError e) {
            checks++;
            return;
        }
        throw new AssertionError("there was memory");
    }

    /** Takes all that is left. build.gradle sets a limit, so that it is not much. */
    private static ByteBuffer takeDirectMemory() {
        var vm = ManagementFactory.getPlatformMXBean(com.sun.management.HotSpotDiagnosticMXBean.class);
        long limit = Long.parseLong(vm.getVMOption("MaxDirectMemorySize").getValue());
        check(limit > 0, "run with -XX:MaxDirectMemorySize");
        noMemory(() -> ByteBuffer.allocateDirect(Math.toIntExact(limit)));  // this first frees what is no longer used
        long used = ManagementFactory.getPlatformMXBeans(BufferPoolMXBean.class).stream()
            .filter(p -> p.getName().equals("direct")).mapToLong(BufferPoolMXBean::getMemoryUsed).sum();
        return ByteBuffer.allocateDirect(Math.toIntExact(limit - used));
    }

    private static void clearsOnlyItsOwn() {
        var store = new OrderStore(6);
        OrderBook book = new OrderBook(store), other = new OrderBook(store);
        var order = new Order();
        var level = new Level();
        for (int id = 1; id <= 6; id++)
            check((id % 2 == 0 ? book : other).add(id, id < 4 ? Side.BID : Side.ASK, 100, 10) == Result.OK, "add");
        check(book.remove(4) == Result.OK && book.replace(2, 20, 99, 5) == Result.OK, "change");
        book.clear();
        check(store.size() == 3 && !book.find(20, order) && !book.find(6, order), "cleared");
        check(book.depth(Side.BID) + book.depth(Side.ASK) == 0, "no levels");
        check(other.find(3, order) && other.best(Side.BID, level) && level.orders() == 2, "the other book");
        check(book.add(2, Side.BID, 98, 1) == Result.OK, "used again");
        book.clear();
        other.clear();
        check(store.size() == 0, "empty");
    }

    /** Whatever the numbers are multiples of, few of them may want the same slot. */
    private static void spreadsNumbers() {
        int count = 1 << 16;
        var store = new OrderStore(count);
        for (long step : new long[] {1, 1_000, 100_000, 100_000_000, 1L << 16, 1L << 20, 1L << 32, 1L << 40}) {
            var wanted = new int[2 * count];
            int most = 0;
            for (int i = 0; i < count; i++) most = Math.max(most, ++wanted[store.home(i * step)]);
            check(most <= 12, most + " in one slot with steps of " + step);
            int used = (int) Arrays.stream(wanted).filter(n -> n > 0).count();
            check(used > count * 3 / 4, "only " + used + " slots with steps of " + step);
        }
    }

    private static void levelBook() {
        var book = new LevelBook();
        var level = new Level();
        book.set(Side.ASK, 100, 10, 2);
        book.set(Side.ASK, 101, 20, 0);
        check(book.endOfEvent() == 0, "changed");
        book.set(Side.ASK, 101, 25, 0);
        check(book.endOfEvent() == 1 && book.level(Side.ASK, 1, level) && level.quantity() == 25, "second");
        book.set(Side.ASK, 102, 0, 0);
        check(book.endOfEvent() == BookSides.UNCHANGED, "there is none");
        book.set(Side.ASK, 100, 0, 0);
        check(book.best(Side.ASK, level) && level.price() == 101, "removed");
        book.clear();
        check(!book.best(Side.ASK, level), "cleared");
    }

    /** Books that are slow and simple. They share nothing with the others but the types. */
    private static final class Reference {
        record Entry(long id, Side side, long price, long quantity) {}

        /** The orders of each book by priority within their price. */
        final List<List<Entry>> books = new ArrayList<>();
        final int capacity;

        Reference(int count, int capacity) {
            this.capacity = capacity;
            for (int i = 0; i < count; i++) books.add(new ArrayList<>());
        }

        int size() { return books.stream().mapToInt(List::size).sum(); }

        boolean has(long id) { return books.stream().anyMatch(b -> indexOf(b, id) >= 0); }

        static int indexOf(List<Entry> book, long id) {
            for (int i = 0; i < book.size(); i++) if (book.get(i).id == id) return i;
            return -1;
        }

        Result add(int number, long id, Side side, long price, long quantity) {
            if (quantity <= 0) return Result.QUANTITY;
            if (has(id)) return Result.DUPLICATE;
            if (size() == capacity) return Result.FULL;
            books.get(number).add(new Entry(id, side, price, quantity));
            return Result.OK;
        }

        Result reduce(int number, long id, long quantity) {
            var book = books.get(number);
            int i = indexOf(book, id);
            if (i < 0) return Result.UNKNOWN;
            var e = book.get(i);
            if (quantity <= 0 || quantity > e.quantity) return Result.QUANTITY;
            if (quantity == e.quantity) book.remove(i);
            else book.set(i, new Entry(id, e.side, e.price, e.quantity - quantity));
            return Result.OK;
        }

        Result remove(int number, long id) {
            return books.get(number).removeIf(e -> e.id == id) ? Result.OK : Result.UNKNOWN;
        }

        Result replace(int number, long id, long newId, long price, long quantity) {
            var book = books.get(number);
            int i = indexOf(book, id);
            if (i < 0) return Result.UNKNOWN;
            if (quantity <= 0) return Result.QUANTITY;
            if (id != newId && has(newId)) return Result.DUPLICATE;
            var side = book.remove(i).side;
            book.add(new Entry(newId, side, price, quantity));
            return Result.OK;
        }

        /** The best first. */
        List<List<Entry>> levels(int number, Side side) {
            var order = side == Side.BID ? Comparator.<Long>reverseOrder() : Comparator.<Long>naturalOrder();
            var levels = new TreeMap<Long, List<Entry>>(order);
            for (var e : books.get(number)) if (e.side == side) levels.computeIfAbsent(e.price, p -> new ArrayList<>()).add(e);
            return new ArrayList<>(levels.values());
        }
    }

    private static long sum(List<Reference.Entry> level) { return level.stream().mapToLong(Reference.Entry::quantity).sum(); }

    private static boolean same(OrderBook book, Detail detail, List<List<Reference.Entry>> expected, Side side) {
        if (book.depth(side) != expected.size()) return false;
        var level = new Level();
        var order = new Order();
        for (int depth = 0; depth < expected.size(); depth++) {
            var e = expected.get(depth);
            if (!book.level(side, depth, level)) return false;
            if (level.price() != e.get(0).price || level.quantity() != sum(e) || level.orders() != e.size()) return false;
            for (var o : e) {
                if (!book.find(o.id, order) || order.id() != o.id || order.quantity() != o.quantity) return false;
                if (order.price() != o.price || order.side() != side) return false;
            }
            if (detail == Detail.BY_LEVEL) continue;
            long ahead = 0;
            int i = 0;
            for (boolean is = book.first(level, order); is; is = book.next(order), i++) {
                if (i == e.size() || order.id() != e.get(i).id || book.quantityAhead(order) != ahead) return false;
                ahead += order.quantity();
            }
            if (i != e.size()) return false;
        }
        return true;
    }

    private static int firstDifference(List<List<Reference.Entry>> a, List<List<Reference.Entry>> b) {
        for (int i = 0; i < Math.max(a.size(), b.size()); i++) {
            if (i >= a.size() || i >= b.size() || a.get(i).get(0).price != b.get(i).get(0).price
                || sum(a.get(i)) != sum(b.get(i))) return i;
        }
        return BookSides.UNCHANGED;
    }

    /** Makes random changes, also ones that must be refused, and compares everything after each. */
    private static void random(int seed, Detail detail, int capacity, int prices, int changes) {
        var random = new Random(seed);
        var store = new OrderStore(capacity);
        var books = new OrderBook[3];
        for (int i = 0; i < books.length; i++) books[i] = new OrderBook(store, detail, 2);  // so that they must grow
        var reference = new Reference(books.length, capacity);
        int refused = 0;
        for (int i = 0; i < changes; i++) {
            String where = "change " + i + " with seed " + seed + " " + detail;
            int number = random.nextInt(books.length);
            var book = books[number];
            var entries = reference.books.get(number);
            long newId = (random.nextInt(capacity * 3 / 2) - 5L) << random.nextInt(2) * 40;
            long id = entries.isEmpty() || random.nextInt(8) == 0 ? newId : entries.get(random.nextInt(entries.size())).id;
            long price = random.nextInt(prices) - prices / 4;
            long quantity = random.nextInt(12) == 0 ? -random.nextInt(2) : 1 + random.nextInt(5);
            var side = random.nextBoolean() ? Side.BID : Side.ASK;
            var bids = reference.levels(number, Side.BID);
            var asks = reference.levels(number, Side.ASK);
            int kind = random.nextInt(10_000);
            boolean fills = i / capacity % 2 == 0;
            Result result = Result.OK, expected = Result.OK;
            if (kind < 10) {
                book.clear();
                entries.clear();
            }
            else if (kind < (fills ? 6_000 : 2_000)) {
                long added = random.nextInt(20) == 0 ? id : newId;
                result = book.add(added, side, price, quantity);
                expected = reference.add(number, added, side, price, quantity);
            }
            else if (kind < 7_500) {
                result = book.remove(id);
                expected = reference.remove(number, id);
            }
            else if (kind < 9_000) {
                result = book.reduce(id, quantity);
                expected = reference.reduce(number, id, quantity);
            }
            else {
                long to = random.nextInt(5) == 0 ? id : newId;
                result = book.replace(id, to, price, quantity);
                expected = reference.replace(number, id, to, price, quantity);
            }
            if (result != Result.OK) refused++;
            check(result == expected, where + ": " + result + ", expected " + expected);
            check(store.size() == reference.size(), where + ": size");
            for (int b = 0; b < books.length; b++) {
                if (b != number && i % 20 != 0) continue;
                for (var s : Side.values()) check(same(books[b], detail, reference.levels(b, s), s), where + ": book " + b);
            }
            int changed = book.endOfEvent();
            check(result == Result.OK || changed == BookSides.UNCHANGED, where + ": changed though refused");
            if (kind >= 10) {
                int first = Math.min(firstDifference(bids, reference.levels(number, Side.BID)),
                    firstDifference(asks, reference.levels(number, Side.ASK)));
                check(first == BookSides.UNCHANGED || first == changed, where + ": depth " + changed + ", expected " + first);
            }
        }
        check(refused > changes / 20 && refused < changes * 3 / 4, "refused " + refused + " of " + changes);
    }

    private static void allocatesNothing() {
        var threads = (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        var store = new OrderStore(1_000);
        var book = new OrderBook(store, Detail.BY_ORDER, 100);
        var level = new Level();
        var order = new Order();
        long sum = 0, allocated = 0;
        for (int round = 0; round < 3; round++) {
            long before = threads.getCurrentThreadAllocatedBytes();
            for (int i = 0; i < 100_000; i++) {
                book.add(i, (i & 1) == 0 ? Side.BID : Side.ASK, i * 7 % 100, 5);
                if (i >= 500) book.reduce(i - 500, 2);
                if (i >= 600) book.replace(i - 600, i + 1_000_000L, i % 100, 4);
                if (i >= 700) book.remove(i - 100 + 1_000_000L - 600);
                if (i >= 700) book.remove(i - 700);
                if (book.best(Side.BID, level)) sum += level.price();
                for (boolean is = book.first(level, order); is; is = book.next(order)) sum += book.quantityAhead(order);
                sum += book.endOfEvent();
            }
            book.clear();
            allocated = threads.getCurrentThreadAllocatedBytes() - before;
        }
        check(sum != 0 && allocated < 1_000, allocated + " bytes were allocated");
    }
}
