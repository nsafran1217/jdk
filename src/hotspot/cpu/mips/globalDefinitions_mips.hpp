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


#ifndef CPU_MIPS_GLOBALDEFINITIONS_MIPS_HPP
#define CPU_MIPS_GLOBALDEFINITIONS_MIPS_HPP

// The N64 ABI keeps sp 16-byte aligned.
const int StackAlignmentInBytes = 16;

const size_t pd_segfault_address = 1024;

// N64 passes 32-bit integers sign-extended to 64 bits, in registers and in 8-byte stack
// slots (as ppc64 and s390 do).
const bool CCallingConventionRequiresIntsAsLongs = true;

// CPU_MULTI_COPY_ATOMIC is deliberately not defined: the conservative choice until the
// R10000 family's ordering is checked (the R10000 is documented as sequentially
// consistent, but this port should not assert that before measuring it).

// lld/scd: 64-bit compare-and-swap is native.
#define SUPPORTS_NATIVE_CX8

// The R10000's I-cache is not coherent with stores, and a patched site can span several
// instructions (lui/ori/dsll/ori): deoptimize rather than patch in place.
#define DEOPTIMIZE_WHEN_PATCHING

#define SUPPORT_MONITOR_COUNT

#define SUPPORT_RESERVED_STACK_AREA

// register_mips.hpp uses the all_RegisterImpls array form (as cpu/riscv does).
#define USE_POINTERS_TO_REGISTER_IMPL_ARRAY

// No CODE_CACHE_SIZE_LIMIT: j/jal reach only within a 256 MB region, so far calls and
// jumps load the target into a register (jalr/jr), wherever the code cache is.

// R10000/R12000/R14000: L1 data line 32 bytes, L1 instruction 64, secondary cache 128.
// False sharing follows the largest coherency line.
#define DEFAULT_CACHE_LINE_SIZE 128

// The default padding size for data structures to avoid false sharing.
#define DEFAULT_PADDING_SIZE DEFAULT_CACHE_LINE_SIZE

#endif // CPU_MIPS_GLOBALDEFINITIONS_MIPS_HPP
