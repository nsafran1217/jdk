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


#include "runtime/globals_extension.hpp"
#include "runtime/java.hpp"
#include "runtime/os.hpp"
#include "runtime/vm_version.hpp"

// IRIX caps a process's address space at rlimit_vmem (2GB on the Octanes, systune). The
// default reservations (1GB of compressed class space, 240MB of tiered code cache, plus the
// heap) left malloc too little: C2 compilations failed in Chunk::new. Smaller defaults,
// as ergonomic values (tiered sizing multiplies a default ReservedCodeCacheSize by five).
void VM_Version::init_before_ergo() {
  if (FLAG_IS_DEFAULT(CompressedClassSpaceSize)) {
    FLAG_SET_ERGO(CompressedClassSpaceSize, 128 * M);
  }
  if (FLAG_IS_DEFAULT(ReservedCodeCacheSize)) {
    FLAG_SET_ERGO(ReservedCodeCacheSize, 64 * M);
  }
}

void VM_Version::initialize() {
  // Misaligned loads and stores trap; IRIX fixes them up in the kernel, far slower than
  // the split accesses HotSpot emits when it knows alignment isn't guaranteed.
  if (!FLAG_IS_DEFAULT(UseUnalignedAccesses)) {
    warning("Unaligned memory access is not available on this CPU");
  }
  FLAG_SET_DEFAULT(UseUnalignedAccesses, false);

  // The R10000 family's madd.d is not documented as fused (one rounding), which
  // Math.fma requires.
  if (UseFMA) {
    warning("FMA instructions are not available on this CPU");
    FLAG_SET_DEFAULT(UseFMA, false);
  }

  // Every intrinsic below needs a hand-written stub; none exists yet. Switching them off
  // here gives a clear warning when one is requested, rather than a crash in a stub
  // that was never written.
  if (UseAES) {
    warning("AES instructions are not available on this CPU");
    FLAG_SET_DEFAULT(UseAES, false);
  }
  if (UseAESIntrinsics) {
    warning("AES intrinsics are not available on this CPU");
    FLAG_SET_DEFAULT(UseAESIntrinsics, false);
  }
  if (UseAESCTRIntrinsics) {
    warning("AES/CTR intrinsics are not available on this CPU");
    FLAG_SET_DEFAULT(UseAESCTRIntrinsics, false);
  }
  if (UseMD5Intrinsics) {
    warning("MD5 intrinsics are not available on this CPU");
    FLAG_SET_DEFAULT(UseMD5Intrinsics, false);
  }
  if (UseSHA) {
    warning("SHA instructions are not available on this CPU");
    FLAG_SET_DEFAULT(UseSHA, false);
  }
  if (UseSHA1Intrinsics) {
    warning("Intrinsics for SHA-1 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseSHA1Intrinsics, false);
  }
  if (UseSHA256Intrinsics) {
    warning("Intrinsics for SHA-224 and SHA-256 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseSHA256Intrinsics, false);
  }
  if (UseSHA512Intrinsics) {
    warning("Intrinsics for SHA-384 and SHA-512 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseSHA512Intrinsics, false);
  }
  if (UseSHA3Intrinsics) {
    warning("Intrinsics for SHA3-224, SHA3-256, SHA3-384 and SHA3-512 crypto hash functions not available on this CPU.");
    FLAG_SET_DEFAULT(UseSHA3Intrinsics, false);
  }
  if (UseCRC32Intrinsics) {
    warning("CRC32 intrinsics are not available on this CPU");
    FLAG_SET_DEFAULT(UseCRC32Intrinsics, false);
  }
  if (UseAdler32Intrinsics) {
    warning("Adler32 intrinsics are not available on this CPU");
    FLAG_SET_DEFAULT(UseAdler32Intrinsics, false);
  }
  if (UseVectorizedMismatchIntrinsic) {
    warning("vectorizedMismatch intrinsic is not available on this CPU.");
    FLAG_SET_DEFAULT(UseVectorizedMismatchIntrinsic, false);
  }

  // C2_MacroAssembler::arrays_hashcode (scalar, riscv's).
  if (FLAG_IS_DEFAULT(UseVectorizedHashCodeIntrinsic)) {
    FLAG_SET_DEFAULT(UseVectorizedHashCodeIntrinsic, true);
  }

  // Only the linear secondary-supers scan is ported (macroAssembler_mips.cpp).
  FLAG_SET_DEFAULT(UseSecondarySupersTable, false);

#ifndef COMPILER2
  // Only C2 prefetches allocations (below).
  FLAG_SET_DEFAULT(AllocatePrefetchDistance, 0);
#else
  // C2's allocation prefetch (mips.ad prefetchalloc: pref 1): one pref per 128-byte secondary
  // cache line, from 512 bytes past the TLAB top (style 3: line-aligned), 6 lines per array and
  // 1 per instance allocation. Measured on biggreen: fresh-memory initialization 38% faster in C
  // (allocpf.c); 64-byte steps or load prefetches (pref 0) are worse. AllocBench (256 elements,
  // with the unrolled zero_words): new byte[] 1819 -> 1349 ns, new char[] 3411 -> 2532 ns,
  // clone 1975 -> 1490 ns, new Object unchanged; style 1 or fewer lines gain less.
  if (FLAG_IS_DEFAULT(AllocatePrefetchStyle)) {
    FLAG_SET_DEFAULT(AllocatePrefetchStyle, 3);
  }
  if (FLAG_IS_DEFAULT(AllocatePrefetchDistance)) {
    FLAG_SET_DEFAULT(AllocatePrefetchDistance, 512);
  }
  if (FLAG_IS_DEFAULT(AllocatePrefetchStepSize)) {
    FLAG_SET_DEFAULT(AllocatePrefetchStepSize, 128);
  }
  if (FLAG_IS_DEFAULT(AllocatePrefetchLines)) {
    FLAG_SET_DEFAULT(AllocatePrefetchLines, 6);
  }
  if (FLAG_IS_DEFAULT(AllocateInstancePrefetchLines)) {
    FLAG_SET_DEFAULT(AllocateInstancePrefetchLines, 1);
  }
  // No vector unit.
  FLAG_SET_DEFAULT(UseSuperWord, false);
  FLAG_SET_DEFAULT(MaxVectorSize, 0);
#endif
}

void VM_Version::initialize_cpu_information(void) {
  // do nothing if cpu info has been initialized
  if (_initialized) {
    return;
  }

  _no_of_cores   = os::processor_count();
  _no_of_threads = _no_of_cores;
  _no_of_sockets = _no_of_cores;
  snprintf(_cpu_name, CPU_TYPE_DESC_BUF_SIZE - 1, "MIPS IV");
  snprintf(_cpu_desc, CPU_DETAILED_DESC_BUF_SIZE, "%s", _cpu_info_string);
  _initialized = true;
}
