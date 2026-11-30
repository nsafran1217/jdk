/*
 * Copyright (c) 2026, IRIX port contributors. All rights reserved.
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
 */


#ifndef CPU_MIPS_GLOBALS_MIPS_HPP
#define CPU_MIPS_GLOBALS_MIPS_HPP

#include "utilities/globalDefinitions.hpp"
#include "utilities/macros.hpp"

// Sets the default values for platform dependent flags used by the runtime system.
// (see globals.hpp)

define_pd_global(bool, ImplicitNullChecks,       true);  // Generate code for implicit null checks
define_pd_global(bool, TrapBasedNullChecks,      false);
define_pd_global(bool, UncommonNullCast,         true);  // Uncommon-trap nulls past to check cast

define_pd_global(bool, DelayCompilerStubsGeneration, COMPILER2_OR_JVMCI);

define_pd_global(uintx, CodeCacheSegmentSize,    64 COMPILER1_AND_COMPILER2_PRESENT(+64));
define_pd_global(intx, CodeEntryAlignment,       64);
define_pd_global(intx, OptoLoopAlignment,        16);

// Stack zones. These are page counts, and IRIX pages are 16 KiB, 4x what the other ports'
// numbers assume, so the counts come from their byte budgets (as on ia64, whose pages
// are also 16 KiB):
//
//                       x86/aarch64/riscv           here
//   shadow    20 pages x 4 KiB =  80 KiB      6 x 16 KiB =  96 KiB
//   yellow     2 pages x 4 KiB =   8 KiB      1 x 16 KiB =  16 KiB
//   red        1 page  x 4 KiB =   4 KiB      1 x 16 KiB =  16 KiB
//   reserved   1 page  x 4 KiB =   4 KiB      1 x 16 KiB =  16 KiB
#define DEFAULT_STACK_SHADOW_PAGES   (6 DEBUG_ONLY(+2))
#define DEFAULT_STACK_YELLOW_PAGES   (1)
#define DEFAULT_STACK_RED_PAGES      (1)
#define DEFAULT_STACK_RESERVED_PAGES (1)

#define MIN_STACK_SHADOW_PAGES   DEFAULT_STACK_SHADOW_PAGES
#define MIN_STACK_YELLOW_PAGES   DEFAULT_STACK_YELLOW_PAGES
#define MIN_STACK_RED_PAGES      DEFAULT_STACK_RED_PAGES
#define MIN_STACK_RESERVED_PAGES (0)

define_pd_global(intx, StackYellowPages,   DEFAULT_STACK_YELLOW_PAGES);
define_pd_global(intx, StackRedPages,      DEFAULT_STACK_RED_PAGES);
define_pd_global(intx, StackShadowPages,   DEFAULT_STACK_SHADOW_PAGES);
define_pd_global(intx, StackReservedPages, DEFAULT_STACK_RESERVED_PAGES);

// Continuations need freeze/thaw support this port doesn't have yet.
define_pd_global(bool, VMContinuations, false);

define_pd_global(bool, RewriteBytecodes,     true);
define_pd_global(bool, RewriteFrequentPairs, true);

define_pd_global(bool, PreserveFramePointer, false);

define_pd_global(uintx, TypeProfileLevel, 0);

define_pd_global(bool, CompactStrings, true);

// Clear short arrays bigger than one word in an arch-specific way
define_pd_global(intx, InitArrayShortSize, BytesPerLong);

define_pd_global(intx, InlineSmallCode, 1000);

#define ARCH_FLAGS(develop,                                                      \
                   product,                                                      \
                   range,                                                        \
                   constraint)                                                   \
                                                                                 \
  product(intx, CacheLineSize, DEFAULT_CACHE_LINE_SIZE,                          \
          "Size in bytes of a CPU cache line")                                   \
          range(wordSize, max_jint)                                              \
                                                                                 \
  product(bool, TraceTraps, false, DIAGNOSTIC,                                   \
          "Trace all traps the signal handler")

#endif // CPU_MIPS_GLOBALS_MIPS_HPP
