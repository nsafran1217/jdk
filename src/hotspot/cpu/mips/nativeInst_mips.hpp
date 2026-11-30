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


#ifndef CPU_MIPS_NATIVEINST_MIPS_HPP
#define CPU_MIPS_NATIVEINST_MIPS_HPP

#include "asm/assembler.hpp"
#include "runtime/icache.hpp"
#include "runtime/os.hpp"

// Code sequences the VM inspects and patches. All fixed-length:
//
//   NativeMovConstReg  lui rd,a; ori rd,rd,b; dsll rd,rd,16; ori rd,rd,c     (li48)
//   NativeCall         bal 1f; nop; .dword dest; 1: ld $t9,0($ra); jalr $t9; nop   (28 bytes)
//                      The patchable Java call: its target is an aligned data word, so
//                      re-targeting is one atomic store and needs no I-cache flush.
//   li48 call          li48 $t9, dest; jalr $t9; nop (runtime calls, never patched)
//   NativeJump         li48 $at, dest; jr $at; nop                           (24 bytes)
//   stop               break 1; .dword message
//   illegal            break 2
//   deopt              break 3
//   post-call nop      nop
//
// li48 materializes a 48-bit value sign-extended from bit 47; IRIX user addresses fit.

enum {
  mips_break_stop    = 1,
  mips_break_illegal = 2,
  mips_break_deopt   = 3
};

class NativeInstruction {
  friend class Relocation;
 public:
  enum { instruction_size = 4 };

  mips::insn_t insn_at(int offset) const { return *(mips::insn_t*)addr_at(offset); }
  void set_insn_at(int offset, mips::insn_t i) { *(mips::insn_t*)addr_at(offset) = i; }

  bool is_nop() const { return insn_at(0) == mips::Nop(); }
  bool is_break(int code) const { return insn_at(0) == mips::Break(code); }
  bool is_stop() const { return is_break(mips_break_stop); }
  bool is_sigill_not_entrant() const { return is_break(mips_break_illegal); }
  bool is_call() const;
  bool is_jump() const;
  bool is_li48() const;
  bool is_safepoint_poll() const;

  // The value an li48 at offset materializes.
  int64_t li48_value(int offset = 0) const;
  // Rewrite the li48 at offset to materialize v (no I-cache flush).
  void set_li48_value(int offset, int64_t v);

  address addr_at(int offset) const { return address(this) + offset; }

  inline friend NativeInstruction* nativeInstruction_at(address addr);

  static bool maybe_cpool_ref(address instr) { return false; }
};

inline NativeInstruction* nativeInstruction_at(address addr) {
  return (NativeInstruction*)addr;
}

class NativeMovConstReg : public NativeInstruction {
 public:
  enum {
    instruction_size = 4 * NativeInstruction::instruction_size,
    next_instruction_offset = instruction_size
  };

  address instruction_address() const { return addr_at(0); }
  address next_instruction_address() const { return addr_at(instruction_size); }

  intptr_t data() const { return (intptr_t)li48_value(0); }
  void set_data(intptr_t x);

  void verify();
  void print();
};

inline NativeMovConstReg* nativeMovConstReg_at(address addr) {
  return (NativeMovConstReg*)addr;
}

inline NativeMovConstReg* nativeMovConstReg_before(address addr) {
  return (NativeMovConstReg*)(addr - NativeMovConstReg::instruction_size);
}

class NativeCall : public NativeInstruction {
 public:
  enum {
    instruction_size = 7 * NativeInstruction::instruction_size,
    return_address_offset = instruction_size,
    data_offset = 2 * NativeInstruction::instruction_size     // the target word, 8-aligned
  };

  static int byte_size() { return instruction_size; }
  address instruction_address() const { return addr_at(0); }
  address next_instruction_address() const { return addr_at(instruction_size); }
  address return_address() const { return addr_at(return_address_offset); }

  address destination() const { return *(address*)addr_at(data_offset); }
  void set_destination(address dest);
  void set_destination_mt_safe(address dest) { set_destination(dest); }

  void verify_alignment() { assert(is_aligned(addr_at(data_offset), BytesPerLong), "call target word must be aligned"); }
  void verify();
  void print();

  static bool is_at(address addr);
  static bool is_call_before(address return_address) {
    return is_at(return_address - return_address_offset);
  }
};

// The unpatched runtime call: li48 $t9, dest; jalr $t9; nop.
class NativeLi48Call : public NativeInstruction {
 public:
  enum { instruction_size = 6 * NativeInstruction::instruction_size };
  address destination() const { return (address)li48_value(0); }
  void set_destination(address dest) { set_li48_value(0, (int64_t)dest); }
  static bool is_at(address addr);
};

inline NativeCall* nativeCall_at(address addr) {
  return (NativeCall*)addr;
}

inline NativeCall* nativeCall_before(address return_address) {
  return (NativeCall*)(return_address - NativeCall::return_address_offset);
}

class NativeJump : public NativeInstruction {
 public:
  enum {
    instruction_size = 6 * NativeInstruction::instruction_size
  };

  address instruction_address() const { return addr_at(0); }
  address next_instruction_address() const { return addr_at(instruction_size); }

  address jump_destination() const { return (address)li48_value(0); }
  void set_jump_destination(address dest);

  static void check_verified_entry_alignment(address entry, address verified_entry) {}
  static void patch_verified_entry(address entry, address verified_entry, address dest);

  void verify();
};

inline NativeJump* nativeJump_at(address addr) {
  return (NativeJump*)addr;
}

class NativeGeneralJump : public NativeJump {
 public:
  static void insert_unconditional(address code_pos, address entry);
  static void replace_mt_safe(address instr_addr, address code_buffer);
};

inline NativeGeneralJump* nativeGeneralJump_at(address addr) {
  return (NativeGeneralJump*)addr;
}

class NativeMovRegMem : public NativeInstruction {
 public:
  enum { instruction_offset = 0 };
  int  num_bytes_to_end_of_patch() const { return NativeInstruction::instruction_size; }
  int  offset() const;
  void set_offset(int x);
  void add_offset_in_bytes(int add_offset) { set_offset(offset() + add_offset); }

  inline friend NativeMovRegMem* nativeMovRegMem_at(address addr);
};

inline NativeMovRegMem* nativeMovRegMem_at(address addr) {
  return (NativeMovRegMem*)addr;
}

class NativeIllegalInstruction : public NativeInstruction {
 public:
  static void insert(address code_pos);
};

class NativePostCallNop : public NativeInstruction {
 public:
  bool check() const { return is_nop(); }
  bool decode(int32_t& oopmap_slot, int32_t& cb_offset) const { return false; }
  bool patch(int32_t oopmap_slot, int32_t cb_offset) { return false; }
  void make_deopt();
};

inline NativePostCallNop* nativePostCallNop_at(address addr) {
  NativePostCallNop* nop = (NativePostCallNop*)addr;
  return nop->check() ? nop : nullptr;
}

class NativeDeoptInstruction : public NativeInstruction {
 public:
  enum { instruction_size = NativeInstruction::instruction_size };

  address instruction_address() const { return addr_at(0); }
  address next_instruction_address() const { return addr_at(instruction_size); }

  void verify();

  static bool is_deopt_at(address instr) { return nativeInstruction_at(instr)->is_break(mips_break_deopt); }
  static void insert(address code_pos);
};

#endif // CPU_MIPS_NATIVEINST_MIPS_HPP
