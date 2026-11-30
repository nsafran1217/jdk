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


#ifndef CPU_MIPS_BYTES_MIPS_HPP
#define CPU_MIPS_BYTES_MIPS_HPP

#include "memory/allStatic.hpp"

// MIPS here is big-endian, Java's byte order: native and Java accessors are the same.
// The packed union makes GCC use lwl/lwr (ldl/ldr) for unaligned accesses.
typedef union mips_unaligned {
  u2 us;
  u4 u;
  u8 ul;
} __attribute__((packed)) mips_unaligned;

class Bytes: AllStatic {
 public:
  static inline u2 get_native_u2(address p) { return ((mips_unaligned*)p)->us; }
  static inline u4 get_native_u4(address p) { return ((mips_unaligned*)p)->u; }
  static inline u8 get_native_u8(address p) { return ((mips_unaligned*)p)->ul; }

  static inline void put_native_u2(address p, u2 x) { ((mips_unaligned*)p)->us = x; }
  static inline void put_native_u4(address p, u4 x) { ((mips_unaligned*)p)->u = x; }
  static inline void put_native_u8(address p, u8 x) { ((mips_unaligned*)p)->ul = x; }

  static inline u2 get_Java_u2(address p) { return get_native_u2(p); }
  static inline u4 get_Java_u4(address p) { return get_native_u4(p); }
  static inline u8 get_Java_u8(address p) { return get_native_u8(p); }

  static inline void put_Java_u2(address p, u2 x) { put_native_u2(p, x); }
  static inline void put_Java_u4(address p, u4 x) { put_native_u4(p, x); }
  static inline void put_Java_u8(address p, u8 x) { put_native_u8(p, x); }

  // Efficient swapping of byte ordering
  static inline u2 swap_u2(u2 x) { return __builtin_bswap16(x); }
  static inline u4 swap_u4(u4 x) { return __builtin_bswap32(x); }
  static inline u8 swap_u8(u8 x) { return __builtin_bswap64(x); }
};

#endif // CPU_MIPS_BYTES_MIPS_HPP
