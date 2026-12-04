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


#ifndef CPU_MIPS_ASSEMBLER_MIPS_HPP
#define CPU_MIPS_ASSEMBLER_MIPS_HPP

#include "asm/register.hpp"
#include "assembler_mips_core.hpp"
#include "code/relocInfo.hpp"
#include "utilities/align.hpp"
#include "utilities/powerOfTwo.hpp"

#define assert_cond(ARG1) assert(ARG1, #ARG1)

// ---------------------------------------------------------------------------
// Register roles (JIT-SCOPE.md). N64: arguments in $a0-$a7 / $f12-$f19, results in
// $v0 / $f0; $s0-$s7, $gp, $fp and $f24-$f31 are callee-saved. Calls into C (PIC) put
// the target in $t9, from which the callee computes its $gp.

// C calling convention
constexpr Register c_rarg0 = a0;
constexpr Register c_rarg1 = a1;
constexpr Register c_rarg2 = a2;
constexpr Register c_rarg3 = a3;
constexpr Register c_rarg4 = a4;
constexpr Register c_rarg5 = a5;
constexpr Register c_rarg6 = a6;
constexpr Register c_rarg7 = a7;

constexpr FloatRegister c_farg0 = f12;
constexpr FloatRegister c_farg1 = f13;
constexpr FloatRegister c_farg2 = f14;
constexpr FloatRegister c_farg3 = f15;
constexpr FloatRegister c_farg4 = f16;
constexpr FloatRegister c_farg5 = f17;
constexpr FloatRegister c_farg6 = f18;
constexpr FloatRegister c_farg7 = f19;

// Java calling convention: the C one shifted by one register, so that a JNI call can put
// JNIEnv* in c_rarg0 without moving everything (as riscv and aarch64 do).
constexpr Register j_rarg0 = c_rarg1;
constexpr Register j_rarg1 = c_rarg2;
constexpr Register j_rarg2 = c_rarg3;
constexpr Register j_rarg3 = c_rarg4;
constexpr Register j_rarg4 = c_rarg5;
constexpr Register j_rarg5 = c_rarg6;
constexpr Register j_rarg6 = c_rarg7;
constexpr Register j_rarg7 = c_rarg0;

constexpr FloatRegister j_farg0 = f12;
constexpr FloatRegister j_farg1 = f13;
constexpr FloatRegister j_farg2 = f14;
constexpr FloatRegister j_farg3 = f15;
constexpr FloatRegister j_farg4 = f16;
constexpr FloatRegister j_farg5 = f17;
constexpr FloatRegister j_farg6 = f18;
constexpr FloatRegister j_farg7 = f19;

// The interpreter's state, in the callee-saved $s0-$s7 (r16-r23) so it survives calls into the VM.
constexpr Register xthread   = r16;   // current JavaThread
constexpr Register xbcp      = r17;   // bytecode pointer
constexpr Register xlocals   = r18;   // address of local 0
constexpr Register xdispatch = r19;   // dispatch table base
constexpr Register esp       = r20;   // Java expression stack pointer
constexpr Register xcpool    = r21;   // ConstantPoolCache
constexpr Register xheapbase = r22;   // compressed oops base
constexpr Register xmethod   = r23;   // current Method*

// Calls into interpreted code pass the caller's sp here (riscv's x19_sender_sp).
constexpr Register rsender_sp = t8;

// Exceptions in flight: the oop and the throwing pc (riscv's x10 and x13).
constexpr Register exception_oop_reg = v0;
constexpr Register exception_pc_reg  = a3;   // riscv x13 (c_rarg3) too

// The interpreter's top-of-stack cache (TosState): the C return registers.
constexpr Register      Rtos = v0;
constexpr FloatRegister Ftos = f0;

// Scratch. $at is the MacroAssembler's own (long immediates, compares); $t9 carries call
// targets into C.
constexpr Register rscratch  = at;
constexpr Register rcall     = t9;

constexpr FloatRegister fscratch = f31;   // C1 allocates f0-f30 (c1_Defs_mips.hpp)

// ---------------------------------------------------------------------------

class Argument {
 public:
  enum {
    n_int_register_parameters_c   = 8,  // a0-a7
    n_float_register_parameters_c = 8,  // f12-f19
    n_int_register_parameters_j   = 8,  // j_rarg0-j_rarg7
    n_float_register_parameters_j = 8   // j_farg0-j_farg7
  };
};

// Base + 16-bit signed displacement (the only MIPS addressing mode), or a literal
// address with relocation for the MacroAssembler to materialize.
class Address {
 public:
  enum mode { no_mode, base_plus_offset, literal };

 private:
  Register _base;
  int64_t  _offset;
  enum mode _mode;
  RelocationHolder _rspec;
  address  _target;

 public:
  Address()
    : _base(noreg), _offset(0), _mode(no_mode), _target(nullptr) {}

  Address(Register base, int64_t offset = 0)
    : _base(base), _offset(offset), _mode(base_plus_offset), _target(nullptr) {}

  Address(Register base, ByteSize disp)
    : _base(base), _offset(in_bytes(disp)), _mode(base_plus_offset), _target(nullptr) {}

  // riscv's (address, relocType) form.
  Address(address target, relocInfo::relocType rtype);
  Address(address target, const RelocationHolder& rspec)
    : _base(noreg), _offset(0), _mode(literal), _rspec(rspec), _target(target) {}

  Register base()   const { assert(_mode == base_plus_offset, "wrong mode"); return _base; }
  int64_t  offset() const { assert(_mode == base_plus_offset, "wrong mode"); return _offset; }
  address  target() const { assert(_mode == literal, "wrong mode"); return _target; }
  bool uses(Register reg) const { return _mode == base_plus_offset && _base == reg; }
  enum mode getMode() const { return _mode; }
  const RelocationHolder& rspec() const { return _rspec; }

  bool has_simm16_offset() const;
  int32_t disp16() const;
};

// An absolute address with a relocation, for the MacroAssembler to materialize (riscv's).
class RuntimeAddress: public Address {
 public:
  RuntimeAddress(address target) : Address(target, runtime_call_Relocation::spec()) {}
};

// An address inside the code being generated (relocated when the code moves).
class InternalAddress: public Address {
 public:
  InternalAddress(address target) : Address(target, internal_word_Relocation::spec(target)) {}
};

class ExternalAddress: public Address {
 public:
  ExternalAddress(address target)
    : Address(target, target == nullptr ? RelocationHolder::none : external_word_Relocation::spec_for_immediate()) {}
};

class Assembler : public AbstractAssembler {
 public:
  enum { instruction_size = 4 };

  // riscv's operand sizes and orderings for atomics (code ported from riscv uses them);
  // on MIPS every ordering is a full sync.
  enum operand_size { int8, int16, int32, uint32, int64 };
  enum Aqrl { relaxed = 0b00, rl = 0b01, aq = 0b10, aqrl = 0b11 };

  Assembler(CodeBuffer* code) : AbstractAssembler(code) {}

  static unsigned int instr_len(unsigned char* instr) { return instruction_size; }
  static unsigned int instr_maxlen()                  { return instruction_size; }

  static bool is_simm16(int64_t x) { return -32768 <= x && x <= 32767; }
  // riscv's immediate test, kept strict for code ported from riscv (any immediate works here).
  static bool is_simm12(int64_t x) { return -2048 <= x && x <= 2047; }
  static bool is_uimm16(int64_t x) { return 0 <= x && x <= 65535; }

  void emit(mips::insn_t insn) { emit_int32((int32_t)insn); }

  // Label resolution: rewrite the branch (or j/jal) at 'branch' to reach 'target'.
  void pd_patch_instruction(address branch, address target, const char* file = nullptr, int line = 0);
  static void patch_branch(address branch, address target);
  static address branch_target(address branch);
  // A branch can't reach its target (+-128KB). In a compiler thread this fails the compile
  // and returns true (the branch is left pointing anywhere: the code is never installed); the
  // method's next compile then uses far branches (use_far_branches(), assembler_mips.cpp).
  static bool abandon_compile_for_far_branch();
  // This compile emits is_far branches as far branches (MacroAssembler::far_branch).
  static bool use_far_branches();

  void nop() { emit(mips::Nop()); }

  // ---- Arithmetic, logic, shifts, multiply/divide, memory, FP (one instruction each)
  void addu(Register rd, Register rs, Register rt) { emit(mips::Addu(rd->encoding(), rs->encoding(), rt->encoding())); }
  void daddu(Register rd, Register rs, Register rt) { emit(mips::Daddu(rd->encoding(), rs->encoding(), rt->encoding())); }
  void subu(Register rd, Register rs, Register rt) { emit(mips::Subu(rd->encoding(), rs->encoding(), rt->encoding())); }
  void dsubu(Register rd, Register rs, Register rt) { emit(mips::Dsubu(rd->encoding(), rs->encoding(), rt->encoding())); }
  void and_(Register rd, Register rs, Register rt) { emit(mips::And(rd->encoding(), rs->encoding(), rt->encoding())); }
  void or_(Register rd, Register rs, Register rt) { emit(mips::Or(rd->encoding(), rs->encoding(), rt->encoding())); }
  void xor_(Register rd, Register rs, Register rt) { emit(mips::Xor(rd->encoding(), rs->encoding(), rt->encoding())); }
  void nor_(Register rd, Register rs, Register rt) { emit(mips::Nor(rd->encoding(), rs->encoding(), rt->encoding())); }
  void slt(Register rd, Register rs, Register rt) { emit(mips::Slt(rd->encoding(), rs->encoding(), rt->encoding())); }
  void sltu(Register rd, Register rs, Register rt) { emit(mips::Sltu(rd->encoding(), rs->encoding(), rt->encoding())); }
  void movz(Register rd, Register rs, Register rt) { emit(mips::Movz(rd->encoding(), rs->encoding(), rt->encoding())); }
  void movn(Register rd, Register rs, Register rt) { emit(mips::Movn(rd->encoding(), rs->encoding(), rt->encoding())); }

  void sllv(Register rd, Register rt, Register rs) { emit(mips::Sllv(rd->encoding(), rt->encoding(), rs->encoding())); }
  void srlv(Register rd, Register rt, Register rs) { emit(mips::Srlv(rd->encoding(), rt->encoding(), rs->encoding())); }
  void srav(Register rd, Register rt, Register rs) { emit(mips::Srav(rd->encoding(), rt->encoding(), rs->encoding())); }
  void dsllv(Register rd, Register rt, Register rs) { emit(mips::Dsllv(rd->encoding(), rt->encoding(), rs->encoding())); }
  void dsrlv(Register rd, Register rt, Register rs) { emit(mips::Dsrlv(rd->encoding(), rt->encoding(), rs->encoding())); }
  void dsrav(Register rd, Register rt, Register rs) { emit(mips::Dsrav(rd->encoding(), rt->encoding(), rs->encoding())); }

  void sll(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Sll(rd->encoding(), rt->encoding(), sa)); }
  void srl(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Srl(rd->encoding(), rt->encoding(), sa)); }
  void sra(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Sra(rd->encoding(), rt->encoding(), sa)); }
  void dsll(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Dsll(rd->encoding(), rt->encoding(), sa)); }
  void dsrl(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Dsrl(rd->encoding(), rt->encoding(), sa)); }
  void dsra(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Dsra(rd->encoding(), rt->encoding(), sa)); }
  void dsll32(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Dsll32(rd->encoding(), rt->encoding(), sa)); }
  void dsrl32(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Dsrl32(rd->encoding(), rt->encoding(), sa)); }
  void dsra32(Register rd, Register rt, int sa) { guarantee(sa >= 0 && sa < 32, "shift amount"); emit(mips::Dsra32(rd->encoding(), rt->encoding(), sa)); }

  void mult(Register rs, Register rt) { emit(mips::Mult(rs->encoding(), rt->encoding())); }
  void multu(Register rs, Register rt) { emit(mips::Multu(rs->encoding(), rt->encoding())); }
  void div(Register rs, Register rt) { emit(mips::Div(rs->encoding(), rt->encoding())); }
  void divu(Register rs, Register rt) { emit(mips::Divu(rs->encoding(), rt->encoding())); }
  void dmult(Register rs, Register rt) { emit(mips::Dmult(rs->encoding(), rt->encoding())); }
  void dmultu(Register rs, Register rt) { emit(mips::Dmultu(rs->encoding(), rt->encoding())); }
  void ddiv(Register rs, Register rt) { emit(mips::Ddiv(rs->encoding(), rt->encoding())); }
  void ddivu(Register rs, Register rt) { emit(mips::Ddivu(rs->encoding(), rt->encoding())); }
  void mfhi(Register rd) { emit(mips::Mfhi(rd->encoding())); }
  void mflo(Register rd) { emit(mips::Mflo(rd->encoding())); }
  void movf(Register rd, Register rs, int cc = 0) { emit(mips::Movf(rd->encoding(), rs->encoding(), cc)); }
  void movt(Register rd, Register rs, int cc = 0) { emit(mips::Movt(rd->encoding(), rs->encoding(), cc)); }

  void addiu(Register rt, Register rs, int64_t imm) { guarantee(is_simm16(imm), "simm16"); emit(mips::Addiu(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void daddiu(Register rt, Register rs, int64_t imm) { guarantee(is_simm16(imm), "simm16"); emit(mips::Daddiu(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void slti(Register rt, Register rs, int64_t imm) { guarantee(is_simm16(imm), "simm16"); emit(mips::Slti(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void sltiu(Register rt, Register rs, int64_t imm) { guarantee(is_simm16(imm), "simm16"); emit(mips::Sltiu(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void andi(Register rt, Register rs, int64_t imm) { guarantee(is_uimm16(imm), "uimm16"); emit(mips::Andi(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void ori(Register rt, Register rs, int64_t imm) { guarantee(is_uimm16(imm), "uimm16"); emit(mips::Ori(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void xori(Register rt, Register rs, int64_t imm) { guarantee(is_uimm16(imm), "uimm16"); emit(mips::Xori(rt->encoding(), rs->encoding(), (int32_t)imm)); }
  void lui(Register rt, int64_t imm) { guarantee(is_uimm16(imm) || is_simm16(imm), "imm16"); emit(mips::Lui(rt->encoding(), (int32_t)imm)); }

  void lb(Register rt, const Address& a) { emit(mips::Lb(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lbu(Register rt, const Address& a) { emit(mips::Lbu(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lh(Register rt, const Address& a) { emit(mips::Lh(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lhu(Register rt, const Address& a) { emit(mips::Lhu(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lw(Register rt, const Address& a) { emit(mips::Lw(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lwu(Register rt, const Address& a) { emit(mips::Lwu(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void ld(Register rt, const Address& a) { emit(mips::Ld(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lwl(Register rt, const Address& a) { emit(mips::Lwl(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lwr(Register rt, const Address& a) { emit(mips::Lwr(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void ldl(Register rt, const Address& a) { emit(mips::Ldl(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void ldr(Register rt, const Address& a) { emit(mips::Ldr(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sb(Register rt, const Address& a) { emit(mips::Sb(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sh(Register rt, const Address& a) { emit(mips::Sh(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sw(Register rt, const Address& a) { emit(mips::Sw(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sd(Register rt, const Address& a) { emit(mips::Sd(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void swl(Register rt, const Address& a) { emit(mips::Swl(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void swr(Register rt, const Address& a) { emit(mips::Swr(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sdl(Register rt, const Address& a) { emit(mips::Sdl(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sdr(Register rt, const Address& a) { emit(mips::Sdr(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void ll(Register rt, const Address& a) { emit(mips::Ll(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lld(Register rt, const Address& a) { emit(mips::Lld(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void sc(Register rt, const Address& a) { emit(mips::Sc(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void scd(Register rt, const Address& a) { emit(mips::Scd(rt->encoding(), a.base()->encoding(), a.disp16())); }
  void lwc1(FloatRegister ft, const Address& a) { emit(mips::Lwc1(ft->encoding(), a.base()->encoding(), a.disp16())); }
  void ldc1(FloatRegister ft, const Address& a) { emit(mips::Ldc1(ft->encoding(), a.base()->encoding(), a.disp16())); }
  void swc1(FloatRegister ft, const Address& a) { emit(mips::Swc1(ft->encoding(), a.base()->encoding(), a.disp16())); }
  void sdc1(FloatRegister ft, const Address& a) { emit(mips::Sdc1(ft->encoding(), a.base()->encoding(), a.disp16())); }
  void lwxc1(FloatRegister fd, Register index, Register base) { emit(mips::Lwxc1(fd->encoding(), index->encoding(), base->encoding())); }
  void ldxc1(FloatRegister fd, Register index, Register base) { emit(mips::Ldxc1(fd->encoding(), index->encoding(), base->encoding())); }
  void swxc1(FloatRegister fs, Register index, Register base) { emit(mips::Swxc1(fs->encoding(), index->encoding(), base->encoding())); }
  void sdxc1(FloatRegister fs, Register index, Register base) { emit(mips::Sdxc1(fs->encoding(), index->encoding(), base->encoding())); }
  void pref(int hint, const Address& a) { emit(mips::Pref(hint, a.base()->encoding(), a.disp16())); }

  void mfc1(Register rt, FloatRegister fs)  { emit(mips::Mfc1(rt->encoding(), fs->encoding())); }
  void dmfc1(Register rt, FloatRegister fs) { emit(mips::Dmfc1(rt->encoding(), fs->encoding())); }
  void mtc1(Register rt, FloatRegister fs)  { emit(mips::Mtc1(rt->encoding(), fs->encoding())); }
  void dmtc1(Register rt, FloatRegister fs) { emit(mips::Dmtc1(rt->encoding(), fs->encoding())); }
  void cfc1(Register rt, int fcr) { emit(mips::Cfc1(rt->encoding(), fcr)); }
  void ctc1(Register rt, int fcr) { emit(mips::Ctc1(rt->encoding(), fcr)); }
  void add_s(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::AddS(fd->encoding(), fs->encoding(), ft->encoding())); }
  void add_d(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::AddD(fd->encoding(), fs->encoding(), ft->encoding())); }
  void sub_s(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::SubS(fd->encoding(), fs->encoding(), ft->encoding())); }
  void sub_d(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::SubD(fd->encoding(), fs->encoding(), ft->encoding())); }
  void mul_s(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::MulS(fd->encoding(), fs->encoding(), ft->encoding())); }
  void mul_d(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::MulD(fd->encoding(), fs->encoding(), ft->encoding())); }
  void div_s(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::DivS(fd->encoding(), fs->encoding(), ft->encoding())); }
  void div_d(FloatRegister fd, FloatRegister fs, FloatRegister ft) { emit(mips::DivD(fd->encoding(), fs->encoding(), ft->encoding())); }
  void sqrt_s(FloatRegister fd, FloatRegister fs) { emit(mips::SqrtS(fd->encoding(), fs->encoding())); }
  void sqrt_d(FloatRegister fd, FloatRegister fs) { emit(mips::SqrtD(fd->encoding(), fs->encoding())); }
  void abs_s(FloatRegister fd, FloatRegister fs) { emit(mips::AbsS(fd->encoding(), fs->encoding())); }
  void abs_d(FloatRegister fd, FloatRegister fs) { emit(mips::AbsD(fd->encoding(), fs->encoding())); }
  void mov_s(FloatRegister fd, FloatRegister fs) { emit(mips::MovS(fd->encoding(), fs->encoding())); }
  void mov_d(FloatRegister fd, FloatRegister fs) { emit(mips::MovD(fd->encoding(), fs->encoding())); }
  void neg_s(FloatRegister fd, FloatRegister fs) { emit(mips::NegS(fd->encoding(), fs->encoding())); }
  void neg_d(FloatRegister fd, FloatRegister fs) { emit(mips::NegD(fd->encoding(), fs->encoding())); }
  void trunc_w_s(FloatRegister fd, FloatRegister fs) { emit(mips::TruncWS(fd->encoding(), fs->encoding())); }
  void trunc_w_d(FloatRegister fd, FloatRegister fs) { emit(mips::TruncWD(fd->encoding(), fs->encoding())); }
  void trunc_l_s(FloatRegister fd, FloatRegister fs) { emit(mips::TruncLS(fd->encoding(), fs->encoding())); }
  void trunc_l_d(FloatRegister fd, FloatRegister fs) { emit(mips::TruncLD(fd->encoding(), fs->encoding())); }
  void round_l_d(FloatRegister fd, FloatRegister fs) { emit(mips::RoundLD(fd->encoding(), fs->encoding())); }
  void floor_l_d(FloatRegister fd, FloatRegister fs) { emit(mips::FloorLD(fd->encoding(), fs->encoding())); }
  void ceil_l_d(FloatRegister fd, FloatRegister fs) { emit(mips::CeilLD(fd->encoding(), fs->encoding())); }
  void cvt_s_d(FloatRegister fd, FloatRegister fs) { emit(mips::CvtSD(fd->encoding(), fs->encoding())); }
  void cvt_s_w(FloatRegister fd, FloatRegister fs) { emit(mips::CvtSW(fd->encoding(), fs->encoding())); }
  void cvt_s_l(FloatRegister fd, FloatRegister fs) { emit(mips::CvtSL(fd->encoding(), fs->encoding())); }
  void cvt_d_s(FloatRegister fd, FloatRegister fs) { emit(mips::CvtDS(fd->encoding(), fs->encoding())); }
  void cvt_d_w(FloatRegister fd, FloatRegister fs) { emit(mips::CvtDW(fd->encoding(), fs->encoding())); }
  void cvt_d_l(FloatRegister fd, FloatRegister fs) { emit(mips::CvtDL(fd->encoding(), fs->encoding())); }
  void cvt_w_s(FloatRegister fd, FloatRegister fs) { emit(mips::CvtWS(fd->encoding(), fs->encoding())); }
  void cvt_w_d(FloatRegister fd, FloatRegister fs) { emit(mips::CvtWD(fd->encoding(), fs->encoding())); }
  void cvt_l_s(FloatRegister fd, FloatRegister fs) { emit(mips::CvtLS(fd->encoding(), fs->encoding())); }
  void cvt_l_d(FloatRegister fd, FloatRegister fs) { emit(mips::CvtLD(fd->encoding(), fs->encoding())); }
  void c_s(mips::FCond cond, FloatRegister fs, FloatRegister ft, int cc = 0) { emit(mips::CmpS(cond, fs->encoding(), ft->encoding(), cc)); }
  void c_d(mips::FCond cond, FloatRegister fs, FloatRegister ft, int cc = 0) { emit(mips::CmpD(cond, fs->encoding(), ft->encoding(), cc)); }
  void movf_d(FloatRegister fd, FloatRegister fs, int cc = 0) { emit(mips::MovfD(fd->encoding(), fs->encoding(), cc)); }
  void movt_d(FloatRegister fd, FloatRegister fs, int cc = 0) { emit(mips::MovtD(fd->encoding(), fs->encoding(), cc)); }
  void movf_s(FloatRegister fd, FloatRegister fs, int cc = 0) { emit(mips::MovfS(fd->encoding(), fs->encoding(), cc)); }
  void movt_s(FloatRegister fd, FloatRegister fs, int cc = 0) { emit(mips::MovtS(fd->encoding(), fs->encoding(), cc)); }

  // ---- Traps, barriers
  void teq(Register rs, Register rt, int code = 0) { emit(mips::Teq(rs->encoding(), rt->encoding(), code)); }
  void tne(Register rs, Register rt, int code = 0) { emit(mips::Tne(rs->encoding(), rt->encoding(), code)); }
  void break_(int code = 0) { emit(mips::Break(code)); }
  void sync() { emit(mips::Sync()); }

  // ---- Branches and jumps. Each one fills its delay slot with a nop: generated code
  // never puts work in a delay slot (filling them is a later optimisation). Offsets are
  // bytes from the branch to the target.
 private:
  int32_t branch_offset(address target) {
    int64_t delta = (int64_t)(target - (pc() + instruction_size));
    guarantee((delta & 3) == 0, "branch target misaligned");
    if (!is_simm16(delta >> 2)) {
      guarantee(abandon_compile_for_far_branch(), "branch target out of range");
      return 0;
    }
    return (int32_t)(delta >> 2);
  }
  // A Label's target, or the current pc (offset -1, a branch to itself) if it isn't bound
  // yet, in which case the branch is recorded for patching.
  address target(Label& L) {
    if (L.is_bound()) return target_addr_for(L);
    L.add_patch_at(code(), locator());
    return pc();
  }
  address target_addr_for(Label& L) { return code()->insts()->start() + L.loc_pos(); }

 public:
  void beq(Register rs, Register rt, address t)  { emit(mips::Beq(rs->encoding(), rt->encoding(), branch_offset(t))); nop(); }
  void bne(Register rs, Register rt, address t)  { emit(mips::Bne(rs->encoding(), rt->encoding(), branch_offset(t))); nop(); }
  void blez(Register rs, address t)  { emit(mips::Blez(rs->encoding(), branch_offset(t))); nop(); }
  void bgtz(Register rs, address t)  { emit(mips::Bgtz(rs->encoding(), branch_offset(t))); nop(); }
  void bltz(Register rs, address t)  { emit(mips::Bltz(rs->encoding(), branch_offset(t))); nop(); }
  void bgez(Register rs, address t)  { emit(mips::Bgez(rs->encoding(), branch_offset(t))); nop(); }
  void bc1t(address t, int cc = 0)   { emit(mips::Bc1t(cc, branch_offset(t))); nop(); }
  void bc1f(address t, int cc = 0)   { emit(mips::Bc1f(cc, branch_offset(t))); nop(); }

  void beq(Register rs, Register rt, Label& L) { beq(rs, rt, target(L)); }
  void bne(Register rs, Register rt, Label& L) { bne(rs, rt, target(L)); }
  void blez(Register rs, Label& L) { blez(rs, target(L)); }
  void bgtz(Register rs, Label& L) { bgtz(rs, target(L)); }
  void bltz(Register rs, Label& L) { bltz(rs, target(L)); }
  void bgez(Register rs, Label& L) { bgez(rs, target(L)); }
  void bc1t(Label& L, int cc = 0)  { bc1t(target(L), cc); }
  void bc1f(Label& L, int cc = 0)  { bc1f(target(L), cc); }
  void b(Label& L) { beq(zr, zr, L); }

  void jr(Register rs)                  { emit(mips::Jr(rs->encoding())); nop(); }
  void jalr(Register rs)                { emit(mips::Jalr(ra->encoding(), rs->encoding())); nop(); }
  void jalr(Register rd, Register rs)   { emit(mips::Jalr(rd->encoding(), rs->encoding())); nop(); }

  // The delay slot of the branch or jump just emitted, so that a following instruction
  // can replace its nop (used where an instruction must run in the slot, e.g. setting
  // the return address register).
  address delay_slot() const { return pc() - instruction_size; }
  // Put the next instruction emitted in the delay slot of the branch just emitted, in place
  // of its nop. Only where nothing (a label, a relocation, a recorded pc) can refer to the
  // slot: right after the branch, in hand-written sequences.
  void into_delay_slot() {
    assert(*(uint32_t*)delay_slot() == 0, "a nop in the delay slot expected");
    code_section()->set_end(delay_slot());
  }
};

#endif // CPU_MIPS_ASSEMBLER_MIPS_HPP
