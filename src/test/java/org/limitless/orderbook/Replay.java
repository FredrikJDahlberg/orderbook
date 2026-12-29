// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

package org.limitless.orderbook;

import java.io.*;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.lang.management.ManagementFactory;
import java.nio.ByteOrder;

/**
 * Makes the books of a day of Nasdaq TotalView-ITCH 5.0, read from standard input, like the C++ version's Replay.cpp.
 * Needs --add-opens=java.base/jdk.internal.misc=ALL-UNNAMED, for Agrona.
 *
 * <pre>
 * digest books          a number for the book after each message, which must be the same as from the C++ version
 * time   books [group]  measures them from 09:30, in groups of 1 or more messages
 * </pre>
 *
 * The books are by_level or by_order. A time is that of a group divided by its size.
 */
public final class Replay {
    private static final int ORDERS = 1 << 22, BOOKS = 65_536, BATCH = 1 << 16;
    private static final long OPEN = 34_200_000_000_000L;
    private static final VarHandle SHORT = view(short[].class), INT = view(int[].class), LONG = view(long[].class);

    private static VarHandle view(Class<?> type) { return MethodHandles.byteArrayViewVarHandle(type, ByteOrder.BIG_ENDIAN); }

    // The messages that change a book, a batch at a time.
    private final InputStream in = new FileInputStream(FileDescriptor.in);
    private final byte[] bytes = new byte[1 << 22];
    private int from, to;
    private final long[] times = new long[BATCH], ids = new long[BATCH], newIds = new long[BATCH];
    private final long[] prices = new long[BATCH], quantities = new long[BATCH];
    private final int[] numbers = new int[BATCH];
    private final byte[] types = new byte[BATCH];
    private final Side[] sides = new Side[BATCH];

    private final OrderStore store = new OrderStore(ORDERS);
    private final OrderBook[] books = new OrderBook[BOOKS];
    private final boolean byOrder;

    private Replay(Detail detail) {
        byOrder = detail == Detail.BY_ORDER;
        for (int i = 0; i < BOOKS; i++) books[i] = new OrderBook(store, detail, 16);
    }

    public static void main(String[] args) throws IOException {
        var replay = new Replay(args[1].equals("by_order") ? Detail.BY_ORDER : Detail.BY_LEVEL);
        if (args[0].equals("digest")) replay.digest();
        else replay.time(args[1], args.length > 2 ? Integer.parseInt(args[2]) : 16);
    }

    /** Whether this many bytes could be read. */
    private boolean need(int count) throws IOException {
        if (to - from >= count) return true;
        System.arraycopy(bytes, from, bytes, 0, to - from);
        to -= from;
        from = 0;
        while (to < count) {
            int n = in.read(bytes, to, bytes.length - to);
            if (n < 0) return false;
            to += n;
        }
        return true;
    }

    /** Returns how many messages were read, which is less than BATCH only at the end, or where the file was cut off. */
    private int read() throws IOException {
        int n = 0;
        while (n < BATCH && need(2)) {
            int length = (short) SHORT.get(bytes, from) & 0xFFFF;
            if (length == 0 || !need(length + 2)) break;
            int m = from + 2;
            from = m + length;
            byte type = bytes[m];
            switch (type) {
                case 'A', 'F' -> {
                    sides[n] = bytes[m + 19] == 'B' ? Side.BID : Side.ASK;
                    quantities[n] = (int) INT.get(bytes, m + 20) & 0xFFFF_FFFFL;
                    prices[n] = (int) INT.get(bytes, m + 32) & 0xFFFF_FFFFL;
                    type = 'A';
                }
                case 'E', 'C', 'X' -> {
                    quantities[n] = (int) INT.get(bytes, m + 19) & 0xFFFF_FFFFL;
                    type = 'R';
                }
                case 'D' -> {}
                case 'U' -> {
                    newIds[n] = (long) LONG.get(bytes, m + 19);
                    quantities[n] = (int) INT.get(bytes, m + 27) & 0xFFFF_FFFFL;
                    prices[n] = (int) INT.get(bytes, m + 31) & 0xFFFF_FFFFL;
                }
                default -> { continue; }
            }
            types[n] = type;
            numbers[n] = (short) SHORT.get(bytes, m + 1) & 0xFFFF;
            times[n] = (long) LONG.get(bytes, m + 3) & 0xFFFF_FFFF_FFFFL;
            ids[n] = (long) LONG.get(bytes, m + 11);
            n++;
        }
        return n;
    }

    private Result apply(OrderBook book, int i) {
        return switch (types[i]) {
            case 'A' -> book.add(ids[i], sides[i], prices[i], quantities[i]);
            case 'R' -> book.reduce(ids[i], quantities[i]);
            case 'D' -> book.remove(ids[i]);
            default -> book.replace(ids[i], newIds[i], prices[i], quantities[i]);
        };
    }

    // digest

    private long digest;
    private final Level level = new Level();
    private final Order order = new Order();

    private void mix(long value) {
        digest = (digest ^ value) * 0x9E3779B97F4A7C15L;
        digest ^= digest >>> 32;
    }

    private void mix(OrderBook book, int most, boolean withOrders) {
        for (var side : Side.values()) {
            mix(book.depth(side));
            for (int depth = 0; depth < most && book.level(side, depth, level); depth++) {
                mix(level.price());
                mix(level.quantity());
                mix(level.orders());
                if (!withOrders) continue;
                for (boolean is = book.first(level, order); is; is = book.next(order)) {
                    mix(order.id());
                    mix(order.quantity());
                }
            }
        }
    }

    private void digest() throws IOException {
        long count = 0, refused = 0;
        for (int size = BATCH; size == BATCH; ) {
            size = read();
            for (int i = 0; i < size; i++) {
                var book = books[numbers[i]];
                var result = apply(book, i);
                if (result != Result.OK) refused++;
                mix(result.ordinal());
                int changed = book.endOfEvent();
                mix(changed == BookSides.UNCHANGED ? -1 : changed);
                mix(book, 3, false);
                if (++count % 20_000_000 == 0) System.out.printf("%d %016x%n", count, digest);
            }
        }
        for (var book : books) mix(book, Integer.MAX_VALUE, byOrder);
        System.out.printf("%d messages, %d refused, %d orders left: %016x%n", count, refused, store.size(), digest);
    }

    // time

    private void time(String name, int group) throws IOException {
        var threads = (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        long[] counts = new long[10_000_000];
        long groups = 0, refused = 0, changed = 0, allocated = 0;
        for (int size = BATCH; size == BATCH; ) {
            size = read();
            boolean measured = size > 0 && times[0] >= OPEN;
            long before = threads.getCurrentThreadAllocatedBytes();
            for (int i = 0; i + group <= size; i += group) {
                long start = System.nanoTime();
                for (int j = i; j < i + group; j++) {
                    var book = books[numbers[j]];
                    if (apply(book, j) != Result.OK) refused++;
                    changed += book.endOfEvent();
                }
                long time = System.nanoTime() - start;
                if (!measured) continue;
                counts[(int) Math.min(time, counts.length - 1)]++;
                groups++;
            }
            if (measured) allocated += threads.getCurrentThreadAllocatedBytes() - before;
        }
        if (changed == 0 || groups == 0) throw new IllegalStateException("nothing was measured");
        System.out.printf("%-10s groups of %2d: p50 %6.1f  p99 %6.1f  p99.9 %7.1f ns per message; %d groups, %d refused, "
            + "%.3f bytes allocated per message%n", name, group, at(counts, groups, 0.5) / (double) group,
            at(counts, groups, 0.99) / (double) group, at(counts, groups, 0.999) / (double) group, groups, refused,
            allocated / (double) (groups * group));
    }

    private static int at(long[] counts, long total, double share) {
        long rank = (long) (share * (total - 1)), sum = 0;
        int value = 0;
        while ((sum += counts[value]) <= rank) value++;
        return value;
    }
}
