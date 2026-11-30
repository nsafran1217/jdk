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


#ifndef CPU_MIPS_MACROASSEMBLER_MIPS_HPP
#define CPU_MIPS_MACROASSEMBLER_MIPS_HPP

#include "asm/assembler.hpp"
#include "asm/assembler.inline.hpp"
#include "code/vmreg.hpp"
#include "metaprogramming/enableIf.hpp"
#include "oops/compressedOops.hpp"
#include "utilities/powerOfTwo.hpp"

// MacroAssembler for MIPS IV / N64.
//
// Conventions every helper follows:
// * $at (rscratch) belongs to the MacroAssembler: any helper may clobber it (long
//   immediates, large offsets, compare-and-branch). Callers never keep a value in it
//   across a helper.
// * $t9 (rcall) is clobbered by every call into C: N64 PIC callees compute $gp from it.
// * Every branch and jump has a nop in its delay slot (the Assembler adds it).
// * Frames have riscv's shape (frame_mips.hpp): enter() saves ra at caller_sp[-1] and fp
//   at caller_sp[-2] and sets fp = caller's sp.

class MacroAssembler : public Assembler {
 public:
  MacroAssembler(CodeBuffer* code) : Assembler(code) {}

  // ---- alignment ----------------------------------------------------------
  void align(int modulus) { align(modulus, 0); }
  void align(int modulus, int target_size) {
    assert(is_aligned(target_size, instruction_size), "instructions are 4 bytes");
    while ((offset() + target_size) % modulus != 0) {
      nop();
    }
  }

  // ---- immediates and addresses -------------------------------------------

  // dst = imm, in as few instructions as the value allows (1 to 6).
  void li(Register dst, int64_t imm);
  // dst = imm in exactly 4 instructions (lui, ori, dsll 16, ori): a 48-bit value, the
  // patchable form (NativeMovConstReg). IRIX user addresses fit.
  void li48(Register dst, int64_t imm);
  void movptr(Register dst, address addr) { li48(dst, (int64_t)(uintptr_t)addr); }
  void movptr(Register dst, uintptr_t imm) { li48(dst, (int64_t)imm); }
  void mov(Register dst, int64_t imm) { li(dst, imm); }
  void mov(Register dst, Register src) { if (dst != src) daddu(dst, src, zr); }
  void mov_metadata(Register dst, Metadata* obj);
  void movoop(Register dst, jobject obj);

  // dst = src + imm for any imm (uses $at when imm doesn't fit 16 bits).
  void add_imm(Register dst, Register src, int64_t imm);
  void sub_imm(Register dst, Register src, int64_t imm) { add_imm(dst, src, -imm); }
  // 32-bit forms, result sign-extended (Java ints are kept sign-extended).
  void addw_imm(Register dst, Register src, int64_t imm);
  void neg(Register dst, Register src)  { dsubu(dst, zr, src); }
  void negw(Register dst, Register src) { subu(dst, zr, src); }
  void notr(Register dst, Register src) { nor_(dst, src, zr); }
  // Sign- and zero-extensions (no seb/seh/dext in MIPS IV).
  void sext_w(Register dst, Register src)  { sll(dst, src, 0); }
  void zext_w(Register dst, Register src)  { dsll32(dst, src, 0); dsrl32(dst, dst, 0); }
  void sext_h(Register dst, Register src)  { dsll32(dst, src, 16); dsra32(dst, dst, 16); }
  void zext_h(Register dst, Register src)  { andi(dst, src, 0xffff); }
  void sext_b(Register dst, Register src)  { dsll32(dst, src, 24); dsra32(dst, dst, 24); }
  void zext_b(Register dst, Register src)  { andi(dst, src, 0xff); }

  // The effective address of adr in dst.
  void lea(Register dst, const Address& adr);

  // ---- loads and stores through an Address of any offset -------------------
  // When the offset doesn't fit 16 bits the address is formed in $at.
  using Assembler::lb;  using Assembler::lbu; using Assembler::lh;  using Assembler::lhu;
  using Assembler::lw;  using Assembler::lwu; using Assembler::ld;
  using Assembler::sb;  using Assembler::sh;  using Assembler::sw;  using Assembler::sd;
  using Assembler::lwc1; using Assembler::ldc1; using Assembler::swc1; using Assembler::sdc1;
  // The Address to use for one access: adr itself, or $at + 0 after forming it.
  Address legitimize(const Address& adr);

  void ld_ptr(Register dst, const Address& a) { ld(dst, legitimize(a)); }
  void st_ptr(Register src, const Address& a) { sd(src, legitimize(a)); }
  void load_sized_value(Register dst, Address src, size_t size_in_bytes, bool is_signed);
  void store_sized_value(Address dst, Register src, size_t size_in_bytes);

  // ---- compare and branch ---------------------------------------------------
  // Compares go through $at. The w forms are for 32-bit values, which this port keeps
  // sign-extended in registers, so they compare the same way.
  void beqz(Register r, Label& L) { beq(r, zr, L); }
  void bnez(Register r, Label& L) { bne(r, zr, L); }
  void blt(Register a, Register b, Label& L)  { slt(rscratch, a, b);  bne(rscratch, zr, L); }
  void bge(Register a, Register b, Label& L)  { slt(rscratch, a, b);  beq(rscratch, zr, L); }
  void bltu(Register a, Register b, Label& L) { sltu(rscratch, a, b); bne(rscratch, zr, L); }
  void bgeu(Register a, Register b, Label& L) { sltu(rscratch, a, b); beq(rscratch, zr, L); }
  void bgt(Register a, Register b, Label& L)  { blt(b, a, L); }
  void ble(Register a, Register b, Label& L)  { bge(b, a, L); }
  void bgtu(Register a, Register b, Label& L) { bltu(b, a, L); }
  void bleu(Register a, Register b, Label& L) { bgeu(b, a, L); }
  using Assembler::bltz; using Assembler::bgez; using Assembler::blez; using Assembler::bgtz;
  void j(Label& L) { b(L); }

  // ---- calls and jumps --------------------------------------------------------
  // Call a C function: target in $t9 (the N64 PIC convention), jalr. Clobbers $t9, ra
  // and every caller-saved register.
  void call_c(address entry);
  void call_c(Register entry);
  // Call or jump to generated code at an absolute address (stubs, the interpreter,
  // nmethods), through $t9: never j/jal, whose reach is one 256 MB region.
  void far_call(address entry);
  void far_jump(address entry);
  void ret() { jr(ra); }

  // ---- frames -------------------------------------------------------------------
  void enter();
  void leave();

  // ---- the thread's frame anchor --------------------------------------------------
  void set_last_Java_frame(Register last_java_sp, Register last_java_fp, Label& L, Register tmp);
  void set_last_Java_frame(Register last_java_sp, Register last_java_fp, address last_java_pc, Register tmp);
  void reset_last_Java_frame(bool clear_fp);

  // ---- calls into the VM ----------------------------------------------------------
  void call_VM(Register oop_result, address entry_point, bool check_exceptions = true);
  void call_VM(Register oop_result, address entry_point, Register arg_1, bool check_exceptions = true);
  void call_VM(Register oop_result, address entry_point, Register arg_1, Register arg_2, bool check_exceptions = true);
  void call_VM(Register oop_result, address entry_point, Register arg_1, Register arg_2, Register arg_3, bool check_exceptions = true);
  // Overloadings with last_Java_sp
  void call_VM(Register oop_result, Register last_java_sp, address entry_point, int number_of_arguments = 0, bool check_exceptions = true);
  void call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, bool check_exceptions = true);
  void call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, Register arg_2, bool check_exceptions = true);
  void call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, Register arg_2, Register arg_3, bool check_exceptions = true);

  void get_vm_result_oop(Register oop_result, Register java_thread);
  void get_vm_result_metadata(Register metadata_result, Register java_thread);

  void super_call_VM_leaf(address entry_point);
  void super_call_VM_leaf(address entry_point, Register arg_0);
  void super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1);
  void super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2);
  void super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2, Register arg_3);
  void call_VM_leaf(address entry_point, int number_of_arguments = 0);
  void call_VM_leaf(address entry_point, Register arg_0);
  void call_VM_leaf(address entry_point, Register arg_0, Register arg_1);
  void call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2);

  void check_pending_exception();

 protected:
  virtual void call_VM_base(Register oop_result, Register java_thread, Register last_java_sp,
                            address entry_point, int number_of_arguments, bool check_exceptions);
  virtual void call_VM_leaf_base(address entry_point, int number_of_arguments, Label* retaddr = nullptr);
  void call_VM_helper(Register oop_result, address entry_point, int number_of_arguments, bool check_exceptions = true);
  virtual void check_and_handle_popframe(Register java_thread) {}
  virtual void check_and_handle_earlyret(Register java_thread) {}
  void pass_arg(Register c_rarg, Register arg) { mov(c_rarg, arg); }

 public:
  // ---- stack banging --------------------------------------------------------------
  // Touch the word offset bytes below sp. Callers stepping through a range step by
  // os::vm_page_size() (16K here).
  void bang_stack_with_offset(int offset);

  // ---- null checks ------------------------------------------------------------------
  static bool needs_explicit_null_check(intptr_t offset);
  static bool uses_implicit_null_check(void* address);
  void null_check(Register reg, int offset = -1);

  // ---- memory barriers ----------------------------------------------------------------
  // MIPS IV has one barrier, sync: every constraint uses it (CPU_MULTI_COPY_ATOMIC is
  // not defined either, until the R10000's ordering is verified).
  void membar(int order_constraint) { if (order_constraint != 0) sync(); }

  // ---- atomics --------------------------------------------------------------------------
  // *addr: if == expected, store new_val. result = 1 on success, 0 on failure (ll/sc
  // loop with sync before and after). Clobbers $at.
  void cmpxchg(Register addr, Register expected, Register new_val, Register result, bool is_long);

  // ---- heap and metadata access -------------------------------------------------------------
  void access_load_at(BasicType type, DecoratorSet decorators, Register dst, Address src,
                      Register tmp1, Register tmp2);
  void access_store_at(BasicType type, DecoratorSet decorators, Address dst, Register val,
                       Register tmp1, Register tmp2, Register tmp3);
  void load_heap_oop(Register dst, Address src, Register tmp1 = noreg,
                     Register tmp2 = noreg, DecoratorSet decorators = 0);
  void load_heap_oop_not_null(Register dst, Address src, Register tmp1 = noreg,
                              Register tmp2 = noreg, DecoratorSet decorators = 0);
  void store_heap_oop(Address dst, Register val, Register tmp1 = noreg,
                      Register tmp2 = noreg, Register tmp3 = noreg, DecoratorSet decorators = 0);
  void store_heap_oop_null(Address dst);
  void resolve_oop_handle(Register result, Register tmp1 = noreg, Register tmp2 = noreg);
  void resolve_jobject(Register value, Register tmp1 = noreg, Register tmp2 = noreg);
  void load_method_holder(Register holder, Register method);
  void load_mirror(Register dst, Register method, Register tmp1 = noreg, Register tmp2 = noreg);
  void load_klass(Register dst, Register src);
  void store_klass(Register dst, Register src);
  void store_klass_gap(Register dst, Register src);
  void decode_klass_not_null(Register r);
  void encode_klass_not_null(Register dst, Register src);
  void encode_heap_oop(Register d, Register s);
  void decode_heap_oop(Register d, Register s);
  void decode_heap_oop_not_null(Register d, Register s);

  // ---- debugging -----------------------------------------------------------------------------------
  // stop(): a break instruction followed by the message's address (the signal handler
  // reports it, os_irix_mips.cpp).
  void stop(const char* msg);
  void should_not_reach_here() { stop("should not reach here"); }
  void verify_oop(Register reg, const char* s = "broken oop") {}
  void verify_oop_addr(Address addr, const char* s = "broken oop addr") {}
  void _verify_oop(Register reg, const char* s, const char* file, int line) {}
  void _verify_oop_addr(Address addr, const char* s, const char* file, int line) {}
  void _verify_method_ptr(Register reg, const char* msg, const char* file, int line) {}
  void _verify_klass_ptr(Register reg, const char* msg, const char* file, int line) {}
  void unimplemented(const char* what = "");

  static void debug64(char* msg, int64_t pc, int64_t regs[]);

  // The size of the inline-cache check at a compiled method's unverified entry.
  static int ic_check_size();
  int ic_check(int end_alignment);

  // A dummy for shared code that asks for it (C2 only).
  virtual bool in_scratch_emit_size() { return false; }
};

#define verify_oop(reg) _verify_oop(reg, "broken oop " #reg, __FILE__, __LINE__)
#define verify_oop_msg(reg, msg) _verify_oop(reg, "broken oop " #reg ", " #msg, __FILE__, __LINE__)
#define verify_oop_addr(addr) _verify_oop_addr(addr, "broken oop addr " #addr, __FILE__, __LINE__)
#define verify_method_ptr(reg) _verify_method_ptr(reg, "broken method " #reg, __FILE__, __LINE__)
#define verify_klass_ptr(reg) _verify_klass_ptr(reg, "broken klass " #reg, __FILE__, __LINE__)

// SkipIfEqual: skip the code emitted in its scope when *flag_addr == value.
class SkipIfEqual {
 private:
  MacroAssembler* _masm;
  Label _label;

 public:
  SkipIfEqual(MacroAssembler*, const bool* flag_addr, bool value);
  ~SkipIfEqual();
};

inline bool AbstractAssembler::pd_check_instruction_mark() { return false; }

#endif // CPU_MIPS_MACROASSEMBLER_MIPS_HPP
