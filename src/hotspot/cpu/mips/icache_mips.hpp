/*
 * Copyright (c) 1997, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026, MIPS port contributors. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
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
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 *
 */

#ifndef CPU_MIPS_ICACHE_MIPS_HPP
#define CPU_MIPS_ICACHE_MIPS_HPP

// Interface for updating the instruction cache. Whenever the VM modifies code, part of
// the processor instruction cache potentially has to be flushed.
//
// The R10000 family's I-cache is not coherent with stores: new code is not seen by
// instruction fetch until it is flushed. IRIX does that with cacheflush(2)
// (icache_mips.cpp), which takes a whole range, so line_size only has to be no larger
// than the smallest line (the primary data cache's 32 bytes).
class ICache : public AbstractICache {
 public:
  enum {
    stub_size      = 16,                // Size of the icache flush stub in bytes (unused: cacheflush(2))
    line_size      = 32,
    log2_line_size = 5
  };
};

#endif // CPU_MIPS_ICACHE_MIPS_HPP
