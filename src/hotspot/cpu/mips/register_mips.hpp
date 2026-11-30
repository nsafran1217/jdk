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


#ifndef CPU_MIPS_REGISTER_MIPS_HPP
#define CPU_MIPS_REGISTER_MIPS_HPP

#include "asm/register.hpp"
#include "utilities/checkedCast.hpp"
#include "utilities/powerOfTwo.hpp"

class VMRegImpl;
typedef VMRegImpl* VMReg;

// MIPS64 general registers, N64 names. $at (1) is the assembler's own scratch register
// here (MacroAssembler uses it for long immediates and compare-and-branch); $k0/$k1 belong
// to the kernel and are never allocated; $gp is callee-saved in N64.
class Register {
 private:
  int _encoding;

  constexpr explicit Register(int encoding) : _encoding(encoding) {}

 public:
  enum {
    number_of_registers      = 32,
    max_slots_per_register   = 2
  };

  class RegisterImpl: public AbstractRegisterImpl {
    friend class Register;

    static constexpr const RegisterImpl* first();

   public:
    // accessors
    constexpr int raw_encoding() const { return checked_cast<int>(this - first()); }
    constexpr int     encoding() const { assert(is_valid(), "invalid register"); return raw_encoding(); }
    constexpr bool    is_valid() const { return 0 <= raw_encoding() && raw_encoding() < number_of_registers; }

    // derived registers, offsets, and addresses
    inline Register successor() const;

    VMReg as_VMReg() const;

    const char* name() const;
  };

  inline friend constexpr Register as_Register(int encoding);

  constexpr Register() : _encoding(-1) {} // noreg

  int operator==(const Register r) const { return _encoding == r._encoding; }
  int operator!=(const Register r) const { return _encoding != r._encoding; }

  constexpr const RegisterImpl* operator->() const { return RegisterImpl::first() + _encoding; }
};

extern Register::RegisterImpl all_RegisterImpls[Register::number_of_registers + 1] INTERNAL_VISIBILITY;

inline constexpr const Register::RegisterImpl* Register::RegisterImpl::first() {
  return all_RegisterImpls + 1;
}

constexpr Register noreg = Register();

inline constexpr Register as_Register(int encoding) {
  if (0 <= encoding && encoding < Register::number_of_registers) {
    return Register(encoding);
  }
  return noreg;
}

inline Register Register::RegisterImpl::successor() const {
  assert(is_valid(), "sanity");
  return as_Register(encoding() + 1);
}

constexpr Register r0  = as_Register( 0);
constexpr Register r1  = as_Register( 1);
constexpr Register r2  = as_Register( 2);
constexpr Register r3  = as_Register( 3);
constexpr Register r4  = as_Register( 4);
constexpr Register r5  = as_Register( 5);
constexpr Register r6  = as_Register( 6);
constexpr Register r7  = as_Register( 7);
constexpr Register r8  = as_Register( 8);
constexpr Register r9  = as_Register( 9);
constexpr Register r10 = as_Register(10);
constexpr Register r11 = as_Register(11);
constexpr Register r12 = as_Register(12);
constexpr Register r13 = as_Register(13);
constexpr Register r14 = as_Register(14);
constexpr Register r15 = as_Register(15);
constexpr Register r16 = as_Register(16);
constexpr Register r17 = as_Register(17);
constexpr Register r18 = as_Register(18);
constexpr Register r19 = as_Register(19);
constexpr Register r20 = as_Register(20);
constexpr Register r21 = as_Register(21);
constexpr Register r22 = as_Register(22);
constexpr Register r23 = as_Register(23);
constexpr Register r24 = as_Register(24);
constexpr Register r25 = as_Register(25);
constexpr Register r26 = as_Register(26);
constexpr Register r27 = as_Register(27);
constexpr Register r28 = as_Register(28);
constexpr Register r29 = as_Register(29);
constexpr Register r30 = as_Register(30);
constexpr Register r31 = as_Register(31);

// N64 names. $s0-$s7 (r16-r23) have none here: HotSpot's typedefs s1/s2/s4/s8 (signed
// integers) take those identifiers. Use r16-r23, or the roles in assembler_mips.hpp.
constexpr Register zr   = r0;
constexpr Register at   = r1;
constexpr Register v0   = r2;
constexpr Register v1   = r3;
constexpr Register a0   = r4;
constexpr Register a1   = r5;
constexpr Register a2   = r6;
constexpr Register a3   = r7;
constexpr Register a4   = r8;
constexpr Register a5   = r9;
constexpr Register a6   = r10;
constexpr Register a7   = r11;
constexpr Register t0   = r12;
constexpr Register t1   = r13;
constexpr Register t2   = r14;
constexpr Register t3   = r15;
constexpr Register t8   = r24;
constexpr Register t9   = r25;
constexpr Register k0   = r26;
constexpr Register k1   = r27;
constexpr Register gp   = r28;
constexpr Register sp   = r29;
constexpr Register fp   = r30;
constexpr Register ra   = r31;

// The floating-point registers: 32 x 64 bits (N64 runs with Status.FR = 1).
class FloatRegister {
 private:
  int _encoding;

  constexpr explicit FloatRegister(int encoding) : _encoding(encoding) {}

 public:
  inline friend constexpr FloatRegister as_FloatRegister(int encoding);

  enum {
    number_of_registers     = 32,
    max_slots_per_register  = 2
  };

  class FloatRegisterImpl: public AbstractRegisterImpl {
    friend class FloatRegister;

    static constexpr const FloatRegisterImpl* first();

   public:
    // accessors
    constexpr int raw_encoding() const { return checked_cast<int>(this - first()); }
    constexpr int     encoding() const { assert(is_valid(), "invalid register"); return raw_encoding(); }
    constexpr bool    is_valid() const { return 0 <= raw_encoding() && raw_encoding() < number_of_registers; }

    // derived registers, offsets, and addresses
    inline FloatRegister successor() const;

    VMReg as_VMReg() const;

    const char* name() const;
  };

  constexpr FloatRegister() : _encoding(-1) {} // fnoreg

  int operator==(const FloatRegister r) const { return _encoding == r._encoding; }
  int operator!=(const FloatRegister r) const { return _encoding != r._encoding; }

  constexpr const FloatRegisterImpl* operator->() const { return FloatRegisterImpl::first() + _encoding; }
};

extern FloatRegister::FloatRegisterImpl all_FloatRegisterImpls[FloatRegister::number_of_registers + 1] INTERNAL_VISIBILITY;

inline constexpr const FloatRegister::FloatRegisterImpl* FloatRegister::FloatRegisterImpl::first() {
  return all_FloatRegisterImpls + 1;
}

constexpr FloatRegister fnoreg = FloatRegister();

inline constexpr FloatRegister as_FloatRegister(int encoding) {
  if (0 <= encoding && encoding < FloatRegister::number_of_registers) {
    return FloatRegister(encoding);
  }
  return fnoreg;
}

inline FloatRegister FloatRegister::FloatRegisterImpl::successor() const {
  assert(is_valid(), "sanity");
  return as_FloatRegister(encoding() + 1);
}

constexpr FloatRegister f0  = as_FloatRegister( 0);
constexpr FloatRegister f1  = as_FloatRegister( 1);
constexpr FloatRegister f2  = as_FloatRegister( 2);
constexpr FloatRegister f3  = as_FloatRegister( 3);
constexpr FloatRegister f4  = as_FloatRegister( 4);
constexpr FloatRegister f5  = as_FloatRegister( 5);
constexpr FloatRegister f6  = as_FloatRegister( 6);
constexpr FloatRegister f7  = as_FloatRegister( 7);
constexpr FloatRegister f8  = as_FloatRegister( 8);
constexpr FloatRegister f9  = as_FloatRegister( 9);
constexpr FloatRegister f10 = as_FloatRegister(10);
constexpr FloatRegister f11 = as_FloatRegister(11);
constexpr FloatRegister f12 = as_FloatRegister(12);
constexpr FloatRegister f13 = as_FloatRegister(13);
constexpr FloatRegister f14 = as_FloatRegister(14);
constexpr FloatRegister f15 = as_FloatRegister(15);
constexpr FloatRegister f16 = as_FloatRegister(16);
constexpr FloatRegister f17 = as_FloatRegister(17);
constexpr FloatRegister f18 = as_FloatRegister(18);
constexpr FloatRegister f19 = as_FloatRegister(19);
constexpr FloatRegister f20 = as_FloatRegister(20);
constexpr FloatRegister f21 = as_FloatRegister(21);
constexpr FloatRegister f22 = as_FloatRegister(22);
constexpr FloatRegister f23 = as_FloatRegister(23);
constexpr FloatRegister f24 = as_FloatRegister(24);
constexpr FloatRegister f25 = as_FloatRegister(25);
constexpr FloatRegister f26 = as_FloatRegister(26);
constexpr FloatRegister f27 = as_FloatRegister(27);
constexpr FloatRegister f28 = as_FloatRegister(28);
constexpr FloatRegister f29 = as_FloatRegister(29);
constexpr FloatRegister f30 = as_FloatRegister(30);
constexpr FloatRegister f31 = as_FloatRegister(31);

// Need to know the total number of registers of all sorts for SharedInfo.
// Define a class that exports it.
class ConcreteRegisterImpl : public AbstractRegisterImpl {
 public:
  enum {
    max_gpr = Register::number_of_registers * Register::max_slots_per_register,
    max_fpr = max_gpr + FloatRegister::number_of_registers * FloatRegister::max_slots_per_register,

    number_of_registers = max_fpr // gpr/fpr
  };
};

typedef AbstractRegSet<Register> RegSet;
typedef AbstractRegSet<FloatRegister> FloatRegSet;

template <>
inline Register AbstractRegSet<Register>::first() {
  uint32_t first = _bitset & -_bitset;
  return first ? as_Register(exact_log2(first)) : noreg;
}

template <>
inline FloatRegister AbstractRegSet<FloatRegister>::first() {
  uint32_t first = _bitset & -_bitset;
  return first ? as_FloatRegister(exact_log2(first)) : fnoreg;
}

#endif // CPU_MIPS_REGISTER_MIPS_HPP
