/*
 * Copyright (c) 2026. IRIX port.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 */
package sun.nio.ch;

import java.io.IOException;
import java.util.Arrays;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.atomic.AtomicBoolean;
import jdk.internal.misc.Unsafe;

/**
 * Poller based on poll(2), for IRIX (no epoll, kqueue or pollset).
 *
 * poll(2) keeps no kernel registration, so the poller thread owns the set of polled file
 * descriptors and passes the whole set to every poll. Registering threads queue the file
 * descriptor and wake the poller through a pipe whose read end is always entry 0.
 *
 * {@code waiting} holds the file descriptors that have a waiter. A registration is one-shot:
 * the poller takes a ready file descriptor out of {@code waiting} (and its poll set) before
 * waking the waiter, and drops file descriptors no longer waiting from its poll set before
 * each poll.
 *
 * A waiter that leaves without being reported (timed out, or woken by Poller.stopPoll when
 * the channel is closed) must wake the poller: IRIX's close(2) of a file descriptor blocks
 * while another thread is in poll(2) on it, and the closing thread is usually that waiter.
 *
 * Only the SYSTEM_THREADS poller mode: the VTHREAD_POLLERS mode needs a file descriptor for
 * each sub-poller that a master poller can poll, which poll(2) has no equivalent of.
 */
class PollPoller extends Poller {
    private static final Unsafe UNSAFE = Unsafe.getUnsafe();

    // struct pollfd { int fd; short events; short revents; }
    private static final int SIZE_POLLFD = 8;
    private static final int FD_OFFSET = 0;
    private static final int EVENT_OFFSET = 4;
    private static final int REVENT_OFFSET = 6;

    private final short event;

    // wakeup pipe: fd0 is polled, fd1 written to
    private final int fd0;
    private final int fd1;
    private final AtomicBoolean wakeupPending = new AtomicBoolean();

    // file descriptors with a waiter, and new registrations for the poller to add
    private final Set<Integer> waiting = ConcurrentHashMap.newKeySet();
    private final ConcurrentLinkedQueue<Integer> added = new ConcurrentLinkedQueue<>();

    // poller thread only: the polled file descriptors and the pollfd array
    private int[] fds = new int[16];
    private int nfds;
    private long pollArray;
    private int pollCapacity;

    PollPoller(boolean read) throws IOException {
        this.event = read ? Net.POLLIN : Net.POLLOUT;
        long pipe = IOUtil.makePipe(false);
        this.fd0 = (int) (pipe >>> 32);
        this.fd1 = (int) pipe;
        ensureCapacity(16 + 1);
    }

    @Override
    void implRegister(int fdVal) throws IOException {
        waiting.add(fdVal);
        added.add(fdVal);
        wakeupPoller();
    }

    @Override
    void implDeregister(int fdVal, boolean polled) {
        // still waiting: not reported by the poller, which may be polling it
        if (waiting.remove(fdVal)) {
            try {
                wakeupPoller();
            } catch (IOException ignore) {
                // dropped at the poller's next wakeup
            }
        }
    }

    private void wakeupPoller() throws IOException {
        if (wakeupPending.compareAndSet(false, true)) {
            IOUtil.write1(fd1, (byte) 0);
        }
    }

    private void ensureCapacity(int n) {
        if (n > pollCapacity) {
            int cap = Math.max(n, pollCapacity * 2);
            long a = UNSAFE.allocateMemory((long) cap * SIZE_POLLFD);
            if (pollArray != 0) {
                UNSAFE.freeMemory(pollArray);
            }
            pollArray = a;
            pollCapacity = cap;
        }
    }

    // the poll set: the new registrations in, the file descriptors no longer waiting out
    private void updatePollSet() {
        Integer fd;
        while ((fd = added.poll()) != null) {
            int v = fd;
            boolean present = false;
            for (int i = 0; i < nfds; i++) {
                if (fds[i] == v) {
                    present = true;
                    break;
                }
            }
            if (!present) {
                if (nfds == fds.length) {
                    fds = Arrays.copyOf(fds, nfds * 2);
                }
                fds[nfds++] = v;
            }
        }
        for (int i = 0; i < nfds; ) {
            if (waiting.contains(fds[i])) {
                i++;
            } else {
                fds[i] = fds[--nfds];
            }
        }
    }

    @Override
    int poll(int timeout) throws IOException {
        updatePollSet();
        int n = nfds + 1;
        ensureCapacity(n);
        long a = pollArray;
        UNSAFE.putInt(a + FD_OFFSET, fd0);
        UNSAFE.putShort(a + EVENT_OFFSET, Net.POLLIN);
        UNSAFE.putShort(a + REVENT_OFFSET, (short) 0);
        for (int i = 0; i < nfds; i++) {
            long p = a + (long) (i + 1) * SIZE_POLLFD;
            UNSAFE.putInt(p + FD_OFFSET, fds[i]);
            UNSAFE.putShort(p + EVENT_OFFSET, event);
            UNSAFE.putShort(p + REVENT_OFFSET, (short) 0);
        }

        int ready = poll0(a, n, timeout);
        if (ready <= 0) {
            return 0;   // timed out or interrupted (EINTR)
        }

        if (UNSAFE.getShort(a + REVENT_OFFSET) != 0) {
            // clear first: a wakeup after this writes again, and its change is already made
            wakeupPending.set(false);
            IOUtil.drain(fd0);
        }
        int polled = 0;
        for (int i = 1; i < n; i++) {
            long p = a + (long) i * SIZE_POLLFD;
            if (UNSAFE.getShort(p + REVENT_OFFSET) != 0) {
                int fd = UNSAFE.getInt(p + FD_OFFSET);
                // left out of the next poll by updatePollSet
                if (waiting.remove(fd)) {
                    polled(fd);
                    polled++;
                }
            }
        }
        return polled;
    }

    private static native int poll0(long pollAddress, int numfds, int timeout);

    static {
        IOUtil.load();
    }
}
