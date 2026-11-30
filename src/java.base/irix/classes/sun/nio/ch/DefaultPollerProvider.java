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

/**
 * Default PollerProvider for IRIX.
 *
 * TODO(IRIX): virtual threads doing blocking socket I/O need a poll(2)-based
 * Poller. Until then creating one fails, which only affects virtual threads
 * that block on sockets.
 */
class DefaultPollerProvider extends PollerProvider {
    DefaultPollerProvider() { }

    @Override
    Poller readPoller(boolean subPoller) throws IOException {
        throw new UnsupportedOperationException("No Poller on IRIX yet");
    }

    @Override
    Poller writePoller(boolean subPoller) throws IOException {
        throw new UnsupportedOperationException("No Poller on IRIX yet");
    }
}
