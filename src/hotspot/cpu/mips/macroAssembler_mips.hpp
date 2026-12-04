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

// riscv code is written for XLEN-bit registers.
constexpr int XLEN = 64;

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
  // pc from a register (riscv's three-register form).
  void set_last_Java_frame(Register last_java_sp, Register last_java_fp, Register last_java_pc) {
    sd(last_java_pc, Address(xthread, in_bytes(JavaThread::frame_anchor_offset() + JavaFrameAnchor::last_Java_pc_offset())));
    set_last_Java_frame(last_java_sp, last_java_fp, (address)nullptr, t0);
  }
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
  // xheapbase = CompressedOops::base(), loaded at run time.
  void reinit_heapbase();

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
  // Heap and metadata access (riscv's).
  void access_load_at(BasicType type, DecoratorSet decorators, Register dst, Address src, Register tmp1, Register tmp2);
  void access_store_at(BasicType type, DecoratorSet decorators, Address dst, Register val, Register tmp1, Register tmp2, Register tmp3);
  void load_heap_oop(Register dst, Address src, Register tmp1, Register tmp2, DecoratorSet decorators = 0);
  void load_heap_oop_not_null(Register dst, Address src, Register tmp1, Register tmp2, DecoratorSet decorators = 0);
  void store_heap_oop(Address dst, Register val, Register tmp1, Register tmp2, Register tmp3, DecoratorSet decorators = 0);
  void store_heap_oop_null(Address dst) { access_store_at(T_OBJECT, IN_HEAP, dst, noreg, noreg, noreg, noreg); }
  void resolve_oop_handle(Register result, Register tmp1, Register tmp2);
  void resolve_weak_handle(Register result, Register tmp1, Register tmp2);
  void resolve_jobject(Register value, Register tmp1, Register tmp2);
  void load_method_holder_cld(Register result, Register method);
  void load_method_holder(Register holder, Register method);
  void load_mirror(Register dst, Register method, Register tmp1, Register tmp2);
  void load_narrow_klass_compact(Register dst, Register src);
  void load_klass(Register dst, Register src, Register tmp = t0);
  void store_klass(Register dst, Register src, Register tmp = t0);
  void store_klass_gap(Register dst, Register src);
  void cmp_klass_compressed(Register oop, Register trial_klass, Register tmp, Label &L, bool equal);
  void decode_klass_not_null(Register r, Register tmp = t0);
  void decode_klass_not_null(Register dst, Register src, Register tmp);
  void encode_klass_not_null(Register r, Register tmp = t0);
  void encode_klass_not_null(Register dst, Register src, Register tmp);
  void encode_heap_oop(Register d, Register s);
  void encode_heap_oop(Register r) { encode_heap_oop(r, r); }
  void encode_heap_oop_not_null(Register r);
  void encode_heap_oop_not_null(Register dst, Register src);
  void decode_heap_oop(Register d, Register s);
  void decode_heap_oop(Register r) { decode_heap_oop(r, r); }
  void decode_heap_oop_not_null(Register r);
  void decode_heap_oop_not_null(Register dst, Register src);


  // ---- riscv's helper vocabulary --------------------------------------------------------
  // The interpreter and stubs are ported from riscv; these give its helpers MIPS bodies
  // with riscv's semantics: 64-bit unless the name ends in w (32-bit, result sign-extended,
  // as Java ints are kept in registers here). Immediates and offsets of any size ($at).
  // riscv's revb* (byte swaps for its little-endian loads of big-endian bytecode
  // operands) have no counterpart: MIPS here is big-endian, so ported code drops them.

  enum Membar_mask_bits {
    StoreStore = 1 << 0,
    LoadStore  = 1 << 1,
    StoreLoad  = 1 << 2,
    LoadLoad   = 1 << 3,
    AnyAny     = LoadStore | StoreLoad | LoadLoad | StoreStore
  };

  void mv(Register rd, Register rs)                    { mov(rd, rs); }
  template<typename T, ENABLE_IF(std::is_integral<T>::value || std::is_enum<T>::value)>
  void mv(Register rd, T imm)                          { li(rd, (int64_t)imm); }
  void mv(Register rd, address addr)                   { li48(rd, (int64_t)(uintptr_t)addr); }
  void la(Register rd, address addr)                   { li48(rd, (int64_t)(uintptr_t)addr); }
  void la(Register rd, const Address& adr);
  void la(Register rd, Label& L);

  void add(Register rd, Register rs1, Register rs2)    { daddu(rd, rs1, rs2); }
  void sub(Register rd, Register rs1, Register rs2)    { dsubu(rd, rs1, rs2); }
  void addw(Register rd, Register rs1, Register rs2)   { addu(rd, rs1, rs2); }
  void subw(Register rd, Register rs1, Register rs2)   { subu(rd, rs1, rs2); }
  void addi(Register rd, Register rs, int64_t imm)     { add_imm(rd, rs, imm); }
  void subi(Register rd, Register rs, int64_t imm)     { add_imm(rd, rs, -imm); }
  void addiw(Register rd, Register rs, int64_t imm)    { addw_imm(rd, rs, imm); }
  void subiw(Register rd, Register rs, int64_t imm)    { addw_imm(rd, rs, -imm); }

  void andr(Register rd, Register rs1, Register rs2)   { and_(rd, rs1, rs2); }
  void orr(Register rd, Register rs1, Register rs2)    { or_(rd, rs1, rs2); }
  void xorr(Register rd, Register rs1, Register rs2)   { xor_(rd, rs1, rs2); }
  void andrw(Register rd, Register rs1, Register rs2)  { and_(rd, rs1, rs2); sll(rd, rd, 0); }
  void orrw(Register rd, Register rs1, Register rs2)   { or_(rd, rs1, rs2); sll(rd, rd, 0); }
  void xorrw(Register rd, Register rs1, Register rs2)  { xor_(rd, rs1, rs2); sll(rd, rd, 0); }
  // Logical immediates: MIPS's are zero-extended 16 bits; anything else goes through $at
  // (so riscv's sign-extended andi(rd, rs, -16) works too).
  void andi(Register rd, Register rs, int64_t imm);
  void ori(Register rd, Register rs, int64_t imm);
  void xori(Register rd, Register rs, int64_t imm);

  void slli(Register rd, Register rs, int sh)  { if (sh < 32) dsll(rd, rs, sh); else dsll32(rd, rs, sh - 32); }
  void srli(Register rd, Register rs, int sh)  { if (sh < 32) dsrl(rd, rs, sh); else dsrl32(rd, rs, sh - 32); }
  void srai(Register rd, Register rs, int sh)  { if (sh < 32) dsra(rd, rs, sh); else dsra32(rd, rs, sh - 32); }
  void slliw(Register rd, Register rs, int sh) { Assembler::sll(rd, rs, sh); }
  void srliw(Register rd, Register rs, int sh) { Assembler::srl(rd, rs, sh); }
  void sraiw(Register rd, Register rs, int sh) { Assembler::sra(rd, rs, sh); }
  void sll(Register rd, Register rs1, Register rs2)  { dsllv(rd, rs1, rs2); }
  void srl(Register rd, Register rs1, Register rs2)  { dsrlv(rd, rs1, rs2); }
  void sra(Register rd, Register rs1, Register rs2)  { dsrav(rd, rs1, rs2); }
  void sllw(Register rd, Register rs1, Register rs2) { sllv(rd, rs1, rs2); }
  void srlw(Register rd, Register rs1, Register rs2) { srlv(rd, rs1, rs2); }
  void sraw(Register rd, Register rs1, Register rs2) { srav(rd, rs1, rs2); }
  using Assembler::sll; using Assembler::srl; using Assembler::sra;

  void mul(Register rd, Register rs1, Register rs2)  { dmult(rs1, rs2); mflo(rd); }
  void mulw(Register rd, Register rs1, Register rs2) { Assembler::mult(rs1, rs2); mflo(rd); }
  // Java division semantics are the callers' business (zero and MIN_VALUE / -1 checks).
  // Java division (the divisor is known non-zero). MIPS leaves MIN_VALUE / -1 UNPREDICTABLE
  // (iris returns garbage), so a -1 divisor takes the negation: quotient -x, remainder 0.
  void div(Register rd, Register rs1, Register rs2)  { java_div(rd, rs1, rs2, true,  false); }
  void divw(Register rd, Register rs1, Register rs2) { java_div(rd, rs1, rs2, false, false); }
  void rem(Register rd, Register rs1, Register rs2)  { java_div(rd, rs1, rs2, true,  true); }
  void remw(Register rd, Register rs1, Register rs2) { java_div(rd, rs1, rs2, false, true); }
  void java_div(Register rd, Register rs1, Register rs2, bool is_long, bool want_rem);

  // rd = rs2 + (rs1 << shamt)
  void shadd(Register rd, Register rs1, Register rs2, Register tmp, int shamt) {
    assert_different_registers(tmp, rs2);
    slli(tmp, rs1, shamt);
    daddu(rd, rs2, tmp);
  }
  // rd = rs & (1 << bit)
  void test_bit(Register rd, Register rs, int bit) {
    if (bit < 16) { Assembler::andi(rd, rs, 1 << bit); }
    else { srli(rd, rs, bit); Assembler::andi(rd, rd, 1); }
  }
  void sext(Register rd, Register rs, int bits) {
    switch (bits) {
      case 32: sext_w(rd, rs); break;
      case 16: sext_h(rd, rs); break;
      case 8:  sext_b(rd, rs); break;
      default: slli(rd, rs, 64 - bits); srai(rd, rd, 64 - bits);
    }
  }
  void zext(Register rd, Register rs, int bits) {
    switch (bits) {
      case 32: zext_w(rd, rs); break;
      case 16: zext_h(rd, rs); break;
      case 8:  zext_b(rd, rs); break;
      default: slli(rd, rs, 64 - bits); srli(rd, rd, 64 - bits);
    }
  }

  // Loads and stores through an Address of any offset.
  void ld(Register rd, const Address& a)  { Assembler::ld(rd, legitimize(a)); }
  void lw(Register rd, const Address& a)  { Assembler::lw(rd, legitimize(a)); }
  void lwu(Register rd, const Address& a) { Assembler::lwu(rd, legitimize(a)); }
  void lh(Register rd, const Address& a)  { Assembler::lh(rd, legitimize(a)); }
  void lhu(Register rd, const Address& a) { Assembler::lhu(rd, legitimize(a)); }
  void lb(Register rd, const Address& a)  { Assembler::lb(rd, legitimize(a)); }
  void lbu(Register rd, const Address& a) { Assembler::lbu(rd, legitimize(a)); }
  void sd(Register rs, const Address& a)  { Assembler::sd(rs, legitimize(a)); }
  void sw(Register rs, const Address& a)  { Assembler::sw(rs, legitimize(a)); }
  void sh(Register rs, const Address& a)  { Assembler::sh(rs, legitimize(a)); }
  void sb(Register rs, const Address& a)  { Assembler::sb(rs, legitimize(a)); }
  void fld(FloatRegister fd, const Address& a) { Assembler::ldc1(fd, legitimize(a)); }
  void flw(FloatRegister fd, const Address& a) { Assembler::lwc1(fd, legitimize(a)); }
  void fsd(FloatRegister fs, const Address& a) { Assembler::sdc1(fs, legitimize(a)); }
  void fsw(FloatRegister fs, const Address& a) { Assembler::swc1(fs, legitimize(a)); }
  void load_unsigned_byte(Register rd, const Address& a)  { lbu(rd, a); }
  void load_signed_byte(Register rd, const Address& a)    { lb(rd, a); }
  void load_unsigned_short(Register rd, const Address& a) { lhu(rd, a); }
  void load_signed_short(Register rd, const Address& a)   { lh(rd, a); }

  // riscv's far-branch flag. MIPS conditional branches reach +-128KB: is_far branches are near
  // ones unless this compile needs far branches (Assembler::use_far_branches). Then each is
  // `near branch to Lfar; b skip; Lfar: la $at, L; jr $at; skip:` (far_branch): only $at is
  // clobbered, and only on the taken path. The same size in every emission of one compile, as
  // C2's node sizes need.
  void far_jump(Label& L) { la(rscratch, L); jr(rscratch); }
  template <typename NearBranch> void far_branch(Label& L, NearBranch near_branch) {
    Label lfar, skip;
    near_branch(lfar);
    b(skip);
    bind(lfar);
    far_jump(L);
    bind(skip);
  }
#define MIPS_FAR1(name) \
  void name(Register r, Label& L, bool is_far) { \
    if (is_far && use_far_branches()) far_branch(L, [&](Label& t) { name(r, t); }); else name(r, L); }
#define MIPS_FAR2(name) \
  void name(Register a, Register b, Label& L, bool is_far) { \
    if (is_far && use_far_branches()) far_branch(L, [&](Label& t) { name(a, b, t); }); else name(a, b, L); }
  MIPS_FAR1(beqz) MIPS_FAR1(bnez)
  MIPS_FAR2(beq) MIPS_FAR2(bne) MIPS_FAR2(blt) MIPS_FAR2(bge) MIPS_FAR2(bltu) MIPS_FAR2(bgeu)
  MIPS_FAR2(bgt) MIPS_FAR2(ble) MIPS_FAR2(bgtu) MIPS_FAR2(bleu)
  void j(Label& L, bool is_far) { if (is_far && use_far_branches()) far_jump(L); else b(L); }
  using Assembler::beq; using Assembler::bne;

  // Immediate forms of the register ALU names
  void add(Register rd, Register rs, int64_t imm)  { add_imm(rd, rs, imm); }
  void sub(Register rd, Register rs, int64_t imm)  { add_imm(rd, rs, -imm); }
  void addw(Register rd, Register rs, int64_t imm) { addw_imm(rd, rs, imm); }
  void subw(Register rd, Register rs, int64_t imm) { addw_imm(rd, rs, -imm); }

  // Native-order (big-endian) loads of possibly misaligned values, a byte at a time.
  void load_short_misaligned(Register dst, Address src, Register tmp, bool is_signed, int granularity = 1);
  void load_int_misaligned(Register dst, Address src, Register tmp, bool is_signed, int granularity = 1);

  void safepoint_poll(Label& slow_path, bool at_return, bool acquire, bool in_nmethod, Register tmp_reg = t0);
  Address argument_address(RegisterOrConstant arg_slot, int extra_slot_offset = 0);
  void orptr(Address adr, RegisterOrConstant src, Register tmp1 = t0, Register tmp2 = t1);
  void incrementw(const Address dst, int32_t value = 1, Register tmp1 = t0, Register tmp2 = t1);
  void inc_held_monitor_count(Register tmp);
  void dec_held_monitor_count(Register tmp);
  void push_cont_fastpath(Register java_thread = xthread);
  void pop_cont_fastpath(Register java_thread = xthread);
#define call_Unimplemented() _call_Unimplemented((address)__PRETTY_FUNCTION__)
  virtual void _call_Unimplemented(address call_site) {
    li48(t1, (int64_t)(uintptr_t)call_site);
    stop("call_Unimplemented");
  }

  // riscv's cmpxchg: result = the value found at addr (or, result_as_bool, whether the
  // store happened). Clobbers $at and $t9.
  void cmpxchg(Register addr, Register expected, Register new_val,
               Assembler::operand_size size, Assembler::Aqrl acquire, Assembler::Aqrl release,
               Register result, bool result_as_bool = false);
  void cmpxchgptr(Register oldv, Register newv, Register addr, Register tmp, Label& succeed, Label* fail);
  void cmpxchg_obj_header(Register oldv, Register newv, Register obj, Register tmp, Label& succeed, Label* fail);

  void check_klass_subtype(Register sub_klass, Register super_klass, Register tmp_reg, Label& L_success);
  void check_klass_subtype_fast_path(Register sub_klass, Register super_klass, Register tmp_reg,
                                     Label* L_success, Label* L_failure, Label* L_slow_path,
                                     Register super_check_offset = noreg);
  void check_klass_subtype_slow_path(Register sub_klass, Register super_klass, Register tmp1_reg,
                                     Register tmp2_reg, Label* L_success, Label* L_failure,
                                     bool set_cond_codes = false);
  void check_klass_subtype_slow_path_linear(Register sub_klass, Register super_klass, Register tmp1_reg,
                                            Register tmp2_reg, Label* L_success, Label* L_failure,
                                            bool set_cond_codes = false);
  void repne_scan(Register addr, Register value, Register count, Register tmp);
  void lightweight_lock(Register basic_lock, Register obj, Register tmp1, Register tmp2, Register tmp3, Label& slow);
  void lightweight_unlock(Register obj, Register tmp1, Register tmp2, Register tmp3, Label& slow);

  void lookup_interface_method(Register recv_klass, Register intf_klass, RegisterOrConstant itable_index,
                               Register method_result, Register scan_tmp, Label& no_such_interface,
                               bool return_method = true);
  void lookup_virtual_method(Register recv_klass, RegisterOrConstant vtable_index, Register method_result);
  void lookup_interface_method_stub(Register recv_klass, Register holder_klass, Register resolved_klass,
                                    Register method_result, Register temp_reg, Register temp_reg2,
                                    int itable_index, Label& L_no_such_interface);
  // The card table's byte_map_base (any 64-bit value).
  void load_byte_map_base(Register reg);
  void clinit_barrier(Register klass, Register tmp, Label* L_fast_path = nullptr, Label* L_slow_path = nullptr);
  void tlab_allocate(Register obj, Register var_size_in_bytes, int con_size_in_bytes,
                     Register tmp1, Register tmp2, Label& slow_case, bool is_far = false);
  // riscv's form_address: here any offset is fine (the loads and stores legitimize).
  Address form_address(Register Rd, Register base, int64_t byte_offset) { return Address(base, byte_offset); }
  // riscv's mv(Rd, address, offset&): Rd = the address, offset = 0.
  void mv(Register rd, address addr, int32_t& offset) { li48(rd, (int64_t)(uintptr_t)addr); offset = 0; }

  // riscv's loads/stores with a temp for far addresses: ours legitimize through $at.
  void ld(Register rd, const Address& a, Register tmp) { ld(rd, a); }
  void sd(Register rs, const Address& a, Register tmp) { sd(rs, a); }
  void sw(Register rs, const Address& a, Register tmp) { sw(rs, a); }
  void sh(Register rs, const Address& a, Register tmp) { sh(rs, a); }
  void sb(Register rs, const Address& a, Register tmp) { sb(rs, a); }
  // The secondary-supers table is off (vm_version_mips.cpp).
  void lookup_secondary_supers_table_var(Register sub_klass, Register r_super_klass, Register result,
                                         Register tmp1, Register tmp2, Register tmp3, Register tmp4,
                                         Label* L_success) { ShouldNotReachHere(); }

  // All registers a C call may change (the N64 caller-saved set).
  void push_CPU_state(bool save_vectors = false, int vector_size_in_bytes = 0) { push_call_clobbered_registers(); }
  void pop_CPU_state(bool restore_vectors = false, int vector_size_in_bytes = 0) { pop_call_clobbered_registers(); }

  // A patchable call (NativeCall): bal; nop; .dword target; ld $t9; jalr; nop, with the
  // target word 8-aligned (a nop first if needed). Returns the call's address.
  address patchable_call(address target, const RelocationHolder& rspec);
  // A relocated call: the NativeCall shape. Returns the call's address.
  address reloc_call(Address entry, Register tmp = t1) { return patchable_call(entry.target(), entry.rspec()); }
  // Continuations are off on this port.
  void post_call_nop();
  static inline void assert_alignment(address pc, int alignment = Assembler::instruction_size) {
    assert(is_aligned(pc, alignment), "bad alignment");
  }

  // Branch to equal if src1 == the word at the literal address src2.
  void cmpptr(Register src1, const Address& src2, Label& equal, Register tmp = t0) {
    assert_different_registers(src1, tmp);
    li48(tmp, (int64_t)(uintptr_t)src2.target());
    ld(tmp, Address(tmp, 0));
    beq(src1, tmp, equal);
  }

  // Bang the stack over size bytes (and the shadow zone) below sp.
  void bang_stack_size(Register size, Register tmp);

  // Native wrapper argument moves, Java convention -> N64 C convention
  // (SharedRuntime::c_calling_convention). tmp must not be $at.
  void move32_64(VMRegPair src, VMRegPair dst, Register tmp = t0);
  void float_move(VMRegPair src, VMRegPair dst, Register tmp = t0);
  void long_move(VMRegPair src, VMRegPair dst, Register tmp = t0);
  void double_move(VMRegPair src, VMRegPair dst, Register tmp = t0);
  void object_move(OopMap* map, int oop_handle_offset, int framesize_in_slots,
                   VMRegPair src, VMRegPair dst, bool is_receiver, int* receiver_offset);

  // ---- C1 support (riscv's names) ----
  void seqz(Register rd, Register rs) { sltiu(rd, rs, 1); }
  void snez(Register rd, Register rs) { sltu(rd, zr, rs); }
  void pause() { nop(); }                         // MIPS IV has no spin hint
  void build_frame(int framesize);
  void remove_frame(int framesize);
  void increment(const Address dst, int64_t value = 1, Register tmp1 = t0, Register tmp2 = t1);
  void decrement(const Address dst, int64_t value = 1, Register tmp1 = t0, Register tmp2 = t1) { increment(dst, -value, tmp1, tmp2); }
  void decrementw(const Address dst, int32_t value = 1, Register tmp1 = t0, Register tmp2 = t1) { incrementw(dst, -value, tmp1, tmp2); }
  void zero_memory(Register addr, Register len, Register tmp);
  void get_thread(Register thread);
  void reserved_stack_check();
  void get_polling_page(Register dest, relocInfo::relocType rtype);
  void read_polling_page(Register r, int32_t offset, relocInfo::relocType rtype);
  // A virtual call through an inline cache: the IC data (t0, see ic_check) then the call.
  address ic_call(address entry, jint method_index = 0);
  // The stub a static call goes through to reach the interpreter (compiledIC_mips.cpp):
  // li48 xmethod, <Method*>; li48 $at, <c2i entry>; jr $at; nop.
  void emit_static_call_stub();
  // Floating-point compare and branch (riscv's float_beq etc.): is_unordered also branches
  // on NaN.
  void float_beq(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void float_bne(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void float_blt(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void float_ble(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void float_bgt(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false) { float_blt(b, a, l, is_far, is_unordered); }
  void float_bge(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false) { float_ble(b, a, l, is_far, is_unordered); }
  void double_beq(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void double_bne(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void double_blt(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void double_ble(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false);
  void double_bgt(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false) { double_blt(b, a, l, is_far, is_unordered); }
  void double_bge(FloatRegister a, FloatRegister b, Label& l, bool is_far = false, bool is_unordered = false) { double_ble(b, a, l, is_far, is_unordered); }
#undef MIPS_FAR1
#define MIPS_FAR1(name) \
  void name(Register r, Label& L, bool is_far) { \
    if (is_far && use_far_branches()) far_branch(L, [&](Label& t) { Assembler::name(r, t); }); else Assembler::name(r, L); }
  MIPS_FAR1(bltz) MIPS_FAR1(bgez) MIPS_FAR1(blez) MIPS_FAR1(bgtz)
#undef MIPS_FAR1
#undef MIPS_FAR2
  using Assembler::bltz; using Assembler::bgez; using Assembler::blez; using Assembler::bgtz;
  // Atomics (ll/sc between full fences); prev, if valid, gets the old value.
  void atomic_xchg(Register prev, Register newv, Register addr);
  void atomic_xchgw(Register prev, Register newv, Register addr);
  void atomic_xchgal(Register prev, Register newv, Register addr) { atomic_xchg(prev, newv, addr); }
  void atomic_xchgalw(Register prev, Register newv, Register addr) { atomic_xchgw(prev, newv, addr); }
  void atomic_xchgwu(Register prev, Register newv, Register addr) { atomic_xchgw(prev, newv, addr); zext(prev, prev, 32); }
  void atomic_xchgalwu(Register prev, Register newv, Register addr) { atomic_xchgwu(prev, newv, addr); }
  void atomic_addal(Register prev, RegisterOrConstant incr, Register addr) { atomic_add(prev, incr, addr); }
  void atomic_addalw(Register prev, RegisterOrConstant incr, Register addr) { atomic_addw(prev, incr, addr); }
  // Off on this port (vm_version_mips.cpp): no immediate FP loads, FMA, CRC32 intrinsics.
  static bool can_fp_imm_load(float imm) { return false; }
  static bool can_dp_imm_load(double imm) { return false; }
  void fli_s(FloatRegister fd, float imm) { ShouldNotReachHere(); }
  void fli_d(FloatRegister fd, double imm) { ShouldNotReachHere(); }
  void fmadd_s(FloatRegister fd, FloatRegister a, FloatRegister b, FloatRegister c) { ShouldNotReachHere(); }
  void fmadd_d(FloatRegister fd, FloatRegister a, FloatRegister b, FloatRegister c) { ShouldNotReachHere(); }
  void update_byte_crc32(Register crc, Register val, Register table) { ShouldNotReachHere(); }

  // Branch and jump forms
  void j(address dest)   { far_jump(dest); }
  void j(const Address& dest)        { far_jump(dest.target()); }
  // A relocated destination (RuntimeAddress etc.) records its relocation at the li48.
  void far_jump(const Address& dest) { if (dest.rspec().type() != relocInfo::none) relocate(dest.rspec()); far_jump(dest.target()); }
  void far_call(const Address& dest) { if (dest.rspec().type() != relocInfo::none) relocate(dest.rspec()); far_call(dest.target()); }
  void rt_call(address dest, Register tmp = t0) { call_c(dest); }

  // One word on the Java expression stack (riscv's push_reg/pop_reg of one register).
  void push_reg(Register r) { subi(esp, esp, wordSize); sd(r, Address(esp, 0)); }
  void pop_reg(Register r)  { ld(r, Address(esp, 0)); addi(esp, esp, wordSize); }

  // N64 caller-saved: v0, v1, a0-a7, t0-t3, t8, t9 and f0-f23 ($at is the assembler's).
  void push_call_clobbered_registers_except(RegSet exclude);
  void pop_call_clobbered_registers_except(RegSet exclude);
  void push_call_clobbered_registers() { push_call_clobbered_registers_except(RegSet()); }
  void pop_call_clobbered_registers()  { pop_call_clobbered_registers_except(RegSet()); }

  // Java's FCSR state (round to nearest, no traps, no flush to zero) after native code.
  void restore_cpu_control_state_after_jni(Register tmp) { ctc1(zr, 31); }

  // Atomic add (ll/sc, full fences): prev, if valid, receives the old value.
  void atomic_add(Register prev, RegisterOrConstant incr, Register addr);
  void atomic_addw(Register prev, RegisterOrConstant incr, Register addr);

  void cast_primitive_type(BasicType type, Register Rt) {
    switch (type) {
      case T_BOOLEAN: sltu(Rt, zr, Rt);  break;
      case T_CHAR   : zext(Rt, Rt, 16);  break;
      case T_BYTE   : sext(Rt, Rt, 8);   break;
      case T_SHORT  : sext(Rt, Rt, 16);  break;
      case T_INT    : sext(Rt, Rt, 32);  break;
      case T_LONG   : /* nothing to do */ break;
      case T_VOID   : /* nothing to do */ break;
      case T_FLOAT  : /* nothing to do */ break;
      case T_DOUBLE : /* nothing to do */ break;
      default: ShouldNotReachHere();
    }
  }
  void jr(Register rs)   { Assembler::jr(rs); }
  void ebreak()          { break_(0); }

  // Push and pop on the native stack (sp), keeping it 16-byte aligned.
  int push_reg(RegSet regs, Register stack);
  int pop_reg(RegSet regs, Register stack);
  int push_fp(FloatRegSet regs, Register stack);
  int pop_fp(FloatRegSet regs, Register stack);

  // FP moves and arithmetic, riscv names
  void fmv_d(FloatRegister fd, FloatRegister fs) { if (fd != fs) mov_d(fd, fs); }
  void fmv_s(FloatRegister fd, FloatRegister fs) { if (fd != fs) mov_s(fd, fs); }
  void fmv_d_x(FloatRegister fd, Register rs)    { dmtc1(rs, fd); }
  void fmv_w_x(FloatRegister fd, Register rs)    { mtc1(rs, fd); }
  void fmv_x_d(Register rd, FloatRegister fs)    { dmfc1(rd, fs); }
  void fmv_x_w(Register rd, FloatRegister fs)    { mfc1(rd, fs); }
  void fadd_s(FloatRegister fd, FloatRegister a, FloatRegister b) { add_s(fd, a, b); }
  void fadd_d(FloatRegister fd, FloatRegister a, FloatRegister b) { add_d(fd, a, b); }
  void fsub_s(FloatRegister fd, FloatRegister a, FloatRegister b) { sub_s(fd, a, b); }
  void fsub_d(FloatRegister fd, FloatRegister a, FloatRegister b) { sub_d(fd, a, b); }
  void fmul_s(FloatRegister fd, FloatRegister a, FloatRegister b) { mul_s(fd, a, b); }
  void fmul_d(FloatRegister fd, FloatRegister a, FloatRegister b) { mul_d(fd, a, b); }
  void fdiv_s(FloatRegister fd, FloatRegister a, FloatRegister b) { div_s(fd, a, b); }
  void fdiv_d(FloatRegister fd, FloatRegister a, FloatRegister b) { div_d(fd, a, b); }
  void fneg_s(FloatRegister fd, FloatRegister fs) { neg_s(fd, fs); }
  void fneg_d(FloatRegister fd, FloatRegister fs) { neg_d(fd, fs); }
  void fabs_d(FloatRegister fd, FloatRegister fs) { abs_d(fd, fs); }
  void fsqrt_d(FloatRegister fd, FloatRegister fs) { sqrt_d(fd, fs); }
  void fcvt_s_d(FloatRegister fd, FloatRegister fs) { cvt_s_d(fd, fs); }
  void fcvt_d_s(FloatRegister fd, FloatRegister fs) { cvt_d_s(fd, fs); }
  // int/long -> float/double: the integer is in a GPR
  void fcvt_s_w(FloatRegister fd, Register rs) { mtc1(rs, fd);  cvt_s_w(fd, fd); }
  void fcvt_d_w(FloatRegister fd, Register rs) { mtc1(rs, fd);  cvt_d_w(fd, fd); }
  void fcvt_s_l(FloatRegister fd, Register rs) { dmtc1(rs, fd); cvt_s_l(fd, fd); }
  void fcvt_d_l(FloatRegister fd, Register rs) { dmtc1(rs, fd); cvt_d_l(fd, fd); }
  // float/double -> int/long with Java semantics (NaN -> 0, saturating); macroAssembler_mips.cpp
  void fcvt_w_s_safe(Register rd, FloatRegister fs, Register tmp = t0);
  void fcvt_w_d_safe(Register rd, FloatRegister fs, Register tmp = t0);
  void fcvt_l_s_safe(Register rd, FloatRegister fs, Register tmp = t0);
  void fcvt_l_d_safe(Register rd, FloatRegister fs, Register tmp = t0);
  // Java fcmpl/fcmpg/dcmpl/dcmpg: result = -1, 0 or 1 (unordered_result for NaN)
  void float_compare(Register result, FloatRegister a, FloatRegister b, int unordered_result);
  void double_compare(Register result, FloatRegister a, FloatRegister b, int unordered_result);
  // lcmp: result = -1, 0 or 1
  void cmp_l2i(Register dst, Register src1, Register src2, Register tmp = t0);

  // ---- C2 vocabulary (riscv names; macroAssembler_mips.cpp) ----
  void cmov_eq(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_ne(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_le(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_leu(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_ge(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_geu(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_lt(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_ltu(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_gt(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_gtu(Register cmp1, Register cmp2, Register dst, Register src);
  void cmov_cmp_fp_eq(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single);
  void cmov_cmp_fp_ne(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single);
  void cmov_cmp_fp_le(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single);
  void cmov_cmp_fp_ge(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single);
  void cmov_cmp_fp_lt(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single);
  void cmov_cmp_fp_gt(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single);
  void cmp_ul2i(Register dst, Register src1, Register src2, Register tmp = t0);
  void cmp_uw2i(Register dst, Register src1, Register src2, Register tmp = t0);
  void mulh(Register rd, Register rs1, Register rs2);
  void mulhu(Register rd, Register rs1, Register rs2);
  void divuw(Register rd, Register rs1, Register rs2);
  void remuw(Register rd, Register rs1, Register rs2);
  void divu(Register rd, Register rs1, Register rs2);
  void remu(Register rd, Register rs1, Register rs2);
  using Assembler::divu;
  void weak_cmpxchg(Register addr, Register expected, Register new_val,
                    Assembler::operand_size size, Assembler::Aqrl acquire,
                    Assembler::Aqrl release, Register result);
  void li32_narrow(Register dst, uint32_t value);
  void set_narrow_oop(Register dst, jobject obj);
  void set_narrow_klass(Register dst, Klass* k);
  address zero_words(Register ptr, Register cnt);
  void zero_words(Register base, uint64_t cnt);
  void fabs_s(FloatRegister fd, FloatRegister fs)  { abs_s(fd, fs); }
  void fsqrt_s(FloatRegister fd, FloatRegister fs) { sqrt_s(fd, fs); }
  static int far_branch_size() { return 6 * 4; }   // li48 $at; jr; nop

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
  int ic_check(int end_alignment = Assembler::instruction_size);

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

#ifdef ASSERT
inline bool AbstractAssembler::pd_check_instruction_mark() { return false; }
#endif

#endif // CPU_MIPS_MACROASSEMBLER_MIPS_HPP
