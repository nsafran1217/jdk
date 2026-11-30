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
import java.nio.channels.AsynchronousChannelGroup;
import java.nio.channels.AsynchronousServerSocketChannel;
import java.nio.channels.AsynchronousSocketChannel;
import java.nio.channels.spi.AsynchronousChannelProvider;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.ThreadFactory;

/**
 * Creates this platform's default AsynchronousChannelProvider.
 *
 * TODO(IRIX): asynchronous socket channels need a poll(2)-based Port (as
 * AixPollPort is for AIX's pollset). Until then they are unsupported;
 * AsynchronousFileChannel does not need a provider and works.
 */
public class DefaultAsynchronousChannelProvider {

    private DefaultAsynchronousChannelProvider() { }

    public static AsynchronousChannelProvider create() {
        return new AsynchronousChannelProvider() {
            private UnsupportedOperationException unsupported() {
                return new UnsupportedOperationException(
                    "Asynchronous socket channels are not supported on IRIX yet");
            }
            @Override
            public AsynchronousChannelGroup openAsynchronousChannelGroup(int nThreads,
                    ThreadFactory threadFactory) throws IOException {
                throw unsupported();
            }
            @Override
            public AsynchronousChannelGroup openAsynchronousChannelGroup(ExecutorService executor,
                    int initialSize) throws IOException {
                throw unsupported();
            }
            @Override
            public AsynchronousServerSocketChannel openAsynchronousServerSocketChannel(
                    AsynchronousChannelGroup group) throws IOException {
                throw unsupported();
            }
            @Override
            public AsynchronousSocketChannel openAsynchronousSocketChannel(
                    AsynchronousChannelGroup group) throws IOException {
                throw unsupported();
            }
        };
    }
}
