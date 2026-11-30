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


#ifndef CPU_MIPS_ASSEMBLER_MIPS_INLINE_HPP
#define CPU_MIPS_ASSEMBLER_MIPS_INLINE_HPP

#include "asm/assembler.inline.hpp"
#include "asm/codeBuffer.hpp"
#include "code/codeCache.hpp"

inline bool Address::has_simm16_offset() const {
  return _mode == base_plus_offset && Assembler::is_simm16(_offset);
}

inline int32_t Address::disp16() const {
  guarantee(has_simm16_offset(), "address offset does not fit 16 bits: use the MacroAssembler");
  return (int32_t)_offset;
}

#endif // CPU_MIPS_ASSEMBLER_MIPS_INLINE_HPP
