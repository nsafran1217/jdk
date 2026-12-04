/*
 * Copyright (c) 2005, 2024, Oracle and/or its affiliates. All rights reserved.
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

#ifndef OS_IRIX_GLOBALS_IRIX_HPP
#define OS_IRIX_GLOBALS_IRIX_HPP

//
// Declare Bsd specific flags. They are not available on other platforms.
//
#define RUNTIME_OS_FLAGS(develop,                                       \
                         develop_pd,                                    \
                         product,                                       \
                         product_pd,                                    \
                         range,                                         \
                         constraint)                                    \
                                                                        \
  product(bool, DumpPerfMapAtExit, false, DIAGNOSTIC,                   \
          "Write a map of the code cache to /tmp/perf-<pid>.map at exit " \
          "(start, size, name, compile level; for tools/jitprof.py)")   \
                                                                        \
  product(ccstr, PCSampleFile, nullptr, DIAGNOSTIC,                     \
          "IRIX: sample the program counter with sprofil(2) over the "  \
          "code cache and libjvm, and write the histogram to this file "\
          "at exit (%p: the pid). Implies DumpPerfMapAtExit, which "    \
          "names the compiled code: tools/jitprof.py")                  \
                                                                        \
  product(intx, PCSampleDelay, 0, DIAGNOSTIC,                           \
          "With PCSampleFile: start sampling this many seconds after "  \
          "VM start (leave out the warm-up)")                           \
          range(0, 86400)                                               \
                                                                        \
  product(bool, PCSampleFast, false, DIAGNOSTIC,                        \
          "With PCSampleFile: sample every 1 ms (sprofil PROF_FAST) "   \
          "instead of every clock tick (10 ms). The kernel's fast path "\
          "is unlocked and leaves the fast clock running (os_irix.cpp)")\
                                                                        \
  product(size_t, IrixPageSize, 0,                                      \
          "IRIX: the page size to ask the kernel for in data and stack "\
          "mappings created after VM start (heap, code cache, "         \
          "metaspace, malloc): pm_setdefault, like dplace(1) "          \
          "-data_pagesize. 0: the system's (16 KB). Sizes the kernel "  \
          "has enabled: sysmp MPSA_LPGSTATS (64K on an Octane)")        \
                                                                        \
  product(bool, IrixBoundThreads, false,                                \
          "IRIX: create Java threads as bound pthreads "                \
          "(PTHREAD_SCOPE_BOUND_NP: each on its own kernel execution "  \
          "vehicle, not multiplexed). Threads that use OpenGL need "    \
          "it: libGL's per-thread page (page 0, which rld maps "        \
          "MAP_LOCAL) vanishes from an unbound thread when another "    \
          "thread forks (tools/gate/glpage.c, 2026-12-04)")             \
                                                                        \
  AARCH64_ONLY(develop(bool, AssertWXAtThreadSync, true,                \
          "Conservatively check W^X thread state at possible safepoint" \
          "or handshake"))

// end of RUNTIME_OS_FLAGS

//
// Defines Bsd-specific default values. The flags are available on all
// platforms, but they may have different default values on other platforms.
//
define_pd_global(size_t, PreTouchParallelChunkSize, 1 * G);
define_pd_global(bool, UseLargePages, false);
define_pd_global(bool, UseLargePagesIndividualAllocation, false);
define_pd_global(bool, UseThreadPriorities, true) ;

#endif // OS_IRIX_GLOBALS_IRIX_HPP
