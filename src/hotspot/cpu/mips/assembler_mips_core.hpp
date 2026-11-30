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

#ifndef CPU_MIPS_ASSEMBLER_MIPS_CORE_HPP
#define CPU_MIPS_ASSEMBLER_MIPS_CORE_HPP

// MIPS IV instruction encodings (R10000 family, 64-bit), as pure functions from operands
// to 32-bit words. No HotSpot dependencies: assembler_mips.hpp emits these, and
// tools/enc-difftest compiles this file on the build host and compares every form with
// GNU as.
//
// Registers are plain numbers here (0-31 for GPRs and FPRs). Branch offsets are in
// instructions, relative to the delay slot (the instruction after the branch), as the
// hardware defines them. Immediates are checked by the caller (Assembler), not here:
// these functions mask.

#include <stdint.h>

namespace mips {

typedef uint32_t insn_t;

// ---------------------------------------------------------------------------
// Formats

constexpr insn_t RType(unsigned op, unsigned rs, unsigned rt, unsigned rd, unsigned sa, unsigned funct) {
  return (insn_t)((op & 0x3f) << 26 | (rs & 0x1f) << 21 | (rt & 0x1f) << 16 |
                  (rd & 0x1f) << 11 | (sa & 0x1f) << 6 | (funct & 0x3f));
}
constexpr insn_t IType(unsigned op, unsigned rs, unsigned rt, int32_t imm) {
  return (insn_t)((op & 0x3f) << 26 | (rs & 0x1f) << 21 | (rt & 0x1f) << 16 | ((uint32_t)imm & 0xffff));
}
constexpr insn_t JType(unsigned op, uint32_t target_words) {
  return (insn_t)((op & 0x3f) << 26 | (target_words & 0x3ffffff));
}

// Primary opcodes
enum : unsigned {
  op_special = 0, op_regimm = 1, op_j = 2, op_jal = 3, op_beq = 4, op_bne = 5, op_blez = 6, op_bgtz = 7,
  op_addi = 8, op_addiu = 9, op_slti = 10, op_sltiu = 11, op_andi = 12, op_ori = 13, op_xori = 14, op_lui = 15,
  op_cop1 = 17, op_cop1x = 19, op_beql = 20, op_bnel = 21, op_blezl = 22, op_bgtzl = 23,
  op_daddi = 24, op_daddiu = 25, op_ldl = 26, op_ldr = 27,
  op_lb = 32, op_lh = 33, op_lwl = 34, op_lw = 35, op_lbu = 36, op_lhu = 37, op_lwr = 38, op_lwu = 39,
  op_sb = 40, op_sh = 41, op_swl = 42, op_sw = 43, op_sdl = 44, op_sdr = 45, op_swr = 46, op_cache = 47,
  op_ll = 48, op_lwc1 = 49, op_pref = 51, op_lld = 52, op_ldc1 = 53, op_ld = 55,
  op_sc = 56, op_swc1 = 57, op_scd = 60, op_sdc1 = 61, op_sd = 63
};

// SPECIAL function codes
enum : unsigned {
  fn_sll = 0, fn_movci = 1, fn_srl = 2, fn_sra = 3, fn_sllv = 4, fn_srlv = 6, fn_srav = 7,
  fn_jr = 8, fn_jalr = 9, fn_movz = 10, fn_movn = 11, fn_syscall = 12, fn_break = 13, fn_sync = 15,
  fn_mfhi = 16, fn_mthi = 17, fn_mflo = 18, fn_mtlo = 19, fn_dsllv = 20, fn_dsrlv = 22, fn_dsrav = 23,
  fn_mult = 24, fn_multu = 25, fn_div = 26, fn_divu = 27, fn_dmult = 28, fn_dmultu = 29, fn_ddiv = 30, fn_ddivu = 31,
  fn_add = 32, fn_addu = 33, fn_sub = 34, fn_subu = 35, fn_and = 36, fn_or = 37, fn_xor = 38, fn_nor = 39,
  fn_slt = 42, fn_sltu = 43, fn_dadd = 44, fn_daddu = 45, fn_dsub = 46, fn_dsubu = 47,
  fn_tge = 48, fn_tgeu = 49, fn_tlt = 50, fn_tltu = 51, fn_teq = 52, fn_tne = 54,
  fn_dsll = 56, fn_dsrl = 58, fn_dsra = 59, fn_dsll32 = 60, fn_dsrl32 = 62, fn_dsra32 = 63
};

// REGIMM rt codes
enum : unsigned {
  ri_bltz = 0, ri_bgez = 1, ri_bltzl = 2, ri_bgezl = 3,
  ri_tgei = 8, ri_tgeiu = 9, ri_tlti = 10, ri_tltiu = 11, ri_teqi = 12, ri_tnei = 14,
  ri_bltzal = 16, ri_bgezal = 17
};

// COP1 rs (fmt) field
enum : unsigned {
  cop1_mf = 0, cop1_dmf = 1, cop1_cf = 2, cop1_mt = 4, cop1_dmt = 5, cop1_ct = 6, cop1_bc = 8,
  fmt_s = 16, fmt_d = 17, fmt_w = 20, fmt_l = 21
};

// COP1 function codes (S/D/W/L formats)
enum : unsigned {
  ff_add = 0, ff_sub = 1, ff_mul = 2, ff_div = 3, ff_sqrt = 4, ff_abs = 5, ff_mov = 6, ff_neg = 7,
  ff_round_l = 8, ff_trunc_l = 9, ff_ceil_l = 10, ff_floor_l = 11,
  ff_round_w = 12, ff_trunc_w = 13, ff_ceil_w = 14, ff_floor_w = 15,
  ff_movcf = 17, ff_movz = 18, ff_movn = 19,
  ff_cvt_s = 32, ff_cvt_d = 33, ff_cvt_w = 36, ff_cvt_l = 37, ff_c = 48
};

// FP compare conditions (c.cond.fmt)
enum FCond : unsigned {
  fc_f = 0, fc_un = 1, fc_eq = 2, fc_ueq = 3, fc_olt = 4, fc_ult = 5, fc_ole = 6, fc_ule = 7,
  fc_sf = 8, fc_ngle = 9, fc_seq = 10, fc_ngl = 11, fc_lt = 12, fc_nge = 13, fc_le = 14, fc_ngt = 15
};

// COP1X function codes
enum : unsigned {
  fx_lwxc1 = 0, fx_ldxc1 = 1, fx_swxc1 = 8, fx_sdxc1 = 9, fx_prefx = 15
};

constexpr insn_t Special(unsigned rs, unsigned rt, unsigned rd, unsigned sa, unsigned fn) {
  return RType(op_special, rs, rt, rd, sa, fn);
}

// ---------------------------------------------------------------------------
// Integer ALU, register forms: rd = rs op rt

#define MIPS_RRR(name, fn) \
  constexpr insn_t name(unsigned rd, unsigned rs, unsigned rt) { return Special(rs, rt, rd, 0, fn); }
MIPS_RRR(Addu,  fn_addu)
MIPS_RRR(Daddu, fn_daddu)
MIPS_RRR(Subu,  fn_subu)
MIPS_RRR(Dsubu, fn_dsubu)
MIPS_RRR(Add,   fn_add)
MIPS_RRR(Dadd,  fn_dadd)
MIPS_RRR(Sub,   fn_sub)
MIPS_RRR(Dsub,  fn_dsub)
MIPS_RRR(And,   fn_and)
MIPS_RRR(Or,    fn_or)
MIPS_RRR(Xor,   fn_xor)
MIPS_RRR(Nor,   fn_nor)
MIPS_RRR(Slt,   fn_slt)
MIPS_RRR(Sltu,  fn_sltu)
MIPS_RRR(Movz,  fn_movz)
MIPS_RRR(Movn,  fn_movn)
#undef MIPS_RRR

// Variable shifts: rd = rt shifted by rs
#define MIPS_SHV(name, fn) \
  constexpr insn_t name(unsigned rd, unsigned rt, unsigned rs) { return Special(rs, rt, rd, 0, fn); }
MIPS_SHV(Sllv,  fn_sllv)
MIPS_SHV(Srlv,  fn_srlv)
MIPS_SHV(Srav,  fn_srav)
MIPS_SHV(Dsllv, fn_dsllv)
MIPS_SHV(Dsrlv, fn_dsrlv)
MIPS_SHV(Dsrav, fn_dsrav)
#undef MIPS_SHV

// Immediate shifts: rd = rt shifted by sa (0-31; the *32 forms add 32)
#define MIPS_SHI(name, fn) \
  constexpr insn_t name(unsigned rd, unsigned rt, unsigned sa) { return Special(0, rt, rd, sa, fn); }
MIPS_SHI(Sll,    fn_sll)
MIPS_SHI(Srl,    fn_srl)
MIPS_SHI(Sra,    fn_sra)
MIPS_SHI(Dsll,   fn_dsll)
MIPS_SHI(Dsrl,   fn_dsrl)
MIPS_SHI(Dsra,   fn_dsra)
MIPS_SHI(Dsll32, fn_dsll32)
MIPS_SHI(Dsrl32, fn_dsrl32)
MIPS_SHI(Dsra32, fn_dsra32)
#undef MIPS_SHI

// Multiply and divide: HI/LO = rs op rt
#define MIPS_MD(name, fn) \
  constexpr insn_t name(unsigned rs, unsigned rt) { return Special(rs, rt, 0, 0, fn); }
MIPS_MD(Mult,   fn_mult)
MIPS_MD(Multu,  fn_multu)
MIPS_MD(Div,    fn_div)
MIPS_MD(Divu,   fn_divu)
MIPS_MD(Dmult,  fn_dmult)
MIPS_MD(Dmultu, fn_dmultu)
MIPS_MD(Ddiv,   fn_ddiv)
MIPS_MD(Ddivu,  fn_ddivu)
#undef MIPS_MD

constexpr insn_t Mfhi(unsigned rd) { return Special(0, 0, rd, 0, fn_mfhi); }
constexpr insn_t Mflo(unsigned rd) { return Special(0, 0, rd, 0, fn_mflo); }
constexpr insn_t Mthi(unsigned rs) { return Special(rs, 0, 0, 0, fn_mthi); }
constexpr insn_t Mtlo(unsigned rs) { return Special(rs, 0, 0, 0, fn_mtlo); }

// Conditional move on an FP condition code: rd = rs if FCC[cc] is false (movf) / true (movt)
constexpr insn_t Movf(unsigned rd, unsigned rs, unsigned cc) { return Special(rs, (cc & 7) << 2 | 0, rd, 0, fn_movci); }
constexpr insn_t Movt(unsigned rd, unsigned rs, unsigned cc) { return Special(rs, (cc & 7) << 2 | 1, rd, 0, fn_movci); }

// ---------------------------------------------------------------------------
// Integer ALU, immediate forms: rt = rs op imm

#define MIPS_RRI(name, op) \
  constexpr insn_t name(unsigned rt, unsigned rs, int32_t imm) { return IType(op, rs, rt, imm); }
MIPS_RRI(Addiu,  op_addiu)
MIPS_RRI(Daddiu, op_daddiu)
MIPS_RRI(Addi,   op_addi)
MIPS_RRI(Daddi,  op_daddi)
MIPS_RRI(Slti,   op_slti)
MIPS_RRI(Sltiu,  op_sltiu)
MIPS_RRI(Andi,   op_andi)
MIPS_RRI(Ori,    op_ori)
MIPS_RRI(Xori,   op_xori)
#undef MIPS_RRI

constexpr insn_t Lui(unsigned rt, int32_t imm) { return IType(op_lui, 0, rt, imm); }

// ---------------------------------------------------------------------------
// Loads and stores: rt <-> [base + simm16]

#define MIPS_MEM(name, op) \
  constexpr insn_t name(unsigned rt, unsigned base, int32_t off) { return IType(op, base, rt, off); }
MIPS_MEM(Lb,  op_lb)
MIPS_MEM(Lbu, op_lbu)
MIPS_MEM(Lh,  op_lh)
MIPS_MEM(Lhu, op_lhu)
MIPS_MEM(Lw,  op_lw)
MIPS_MEM(Lwu, op_lwu)
MIPS_MEM(Ld,  op_ld)
MIPS_MEM(Lwl, op_lwl)
MIPS_MEM(Lwr, op_lwr)
MIPS_MEM(Ldl, op_ldl)
MIPS_MEM(Ldr, op_ldr)
MIPS_MEM(Sb,  op_sb)
MIPS_MEM(Sh,  op_sh)
MIPS_MEM(Sw,  op_sw)
MIPS_MEM(Sd,  op_sd)
MIPS_MEM(Swl, op_swl)
MIPS_MEM(Swr, op_swr)
MIPS_MEM(Sdl, op_sdl)
MIPS_MEM(Sdr, op_sdr)
MIPS_MEM(Ll,  op_ll)
MIPS_MEM(Lld, op_lld)
MIPS_MEM(Sc,  op_sc)
MIPS_MEM(Scd, op_scd)
// FP: ft <-> [base + simm16]
MIPS_MEM(Lwc1, op_lwc1)
MIPS_MEM(Ldc1, op_ldc1)
MIPS_MEM(Swc1, op_swc1)
MIPS_MEM(Sdc1, op_sdc1)
#undef MIPS_MEM

// pref hint, [base + simm16]; cache op, [base + simm16]
constexpr insn_t Pref(unsigned hint, unsigned base, int32_t off) { return IType(op_pref, base, hint, off); }
constexpr insn_t Cache(unsigned cop, unsigned base, int32_t off) { return IType(op_cache, base, cop, off); }

// Indexed FP loads/stores (COP1X): fd/fs <-> [base + index]
constexpr insn_t Lwxc1(unsigned fd, unsigned index, unsigned base) { return RType(op_cop1x, base, index, 0, fd, fx_lwxc1); }
constexpr insn_t Ldxc1(unsigned fd, unsigned index, unsigned base) { return RType(op_cop1x, base, index, 0, fd, fx_ldxc1); }
constexpr insn_t Swxc1(unsigned fs, unsigned index, unsigned base) { return RType(op_cop1x, base, index, fs, 0, fx_swxc1); }
constexpr insn_t Sdxc1(unsigned fs, unsigned index, unsigned base) { return RType(op_cop1x, base, index, fs, 0, fx_sdxc1); }

// ---------------------------------------------------------------------------
// Branches and jumps. off is in instructions from the delay slot.

constexpr insn_t Beq(unsigned rs, unsigned rt, int32_t off)  { return IType(op_beq, rs, rt, off); }
constexpr insn_t Bne(unsigned rs, unsigned rt, int32_t off)  { return IType(op_bne, rs, rt, off); }
constexpr insn_t Beql(unsigned rs, unsigned rt, int32_t off) { return IType(op_beql, rs, rt, off); }
constexpr insn_t Bnel(unsigned rs, unsigned rt, int32_t off) { return IType(op_bnel, rs, rt, off); }
constexpr insn_t Blez(unsigned rs, int32_t off)  { return IType(op_blez, rs, 0, off); }
constexpr insn_t Bgtz(unsigned rs, int32_t off)  { return IType(op_bgtz, rs, 0, off); }
constexpr insn_t Blezl(unsigned rs, int32_t off) { return IType(op_blezl, rs, 0, off); }
constexpr insn_t Bgtzl(unsigned rs, int32_t off) { return IType(op_bgtzl, rs, 0, off); }
constexpr insn_t Bltz(unsigned rs, int32_t off)   { return IType(op_regimm, rs, ri_bltz, off); }
constexpr insn_t Bgez(unsigned rs, int32_t off)   { return IType(op_regimm, rs, ri_bgez, off); }
constexpr insn_t Bltzl(unsigned rs, int32_t off)  { return IType(op_regimm, rs, ri_bltzl, off); }
constexpr insn_t Bgezl(unsigned rs, int32_t off)  { return IType(op_regimm, rs, ri_bgezl, off); }
constexpr insn_t Bltzal(unsigned rs, int32_t off) { return IType(op_regimm, rs, ri_bltzal, off); }
constexpr insn_t Bgezal(unsigned rs, int32_t off) { return IType(op_regimm, rs, ri_bgezal, off); }

// j/jal: target_words is (address >> 2); the top 4 bits of the address come from the delay slot's PC.
constexpr insn_t J(uint32_t target_words)   { return JType(op_j, target_words); }
constexpr insn_t Jal(uint32_t target_words) { return JType(op_jal, target_words); }
constexpr insn_t Jr(unsigned rs)                 { return Special(rs, 0, 0, 0, fn_jr); }
constexpr insn_t Jalr(unsigned rd, unsigned rs)  { return Special(rs, 0, rd, 0, fn_jalr); }

// FP branches on condition code cc: bc1f/bc1t (nd = 1: the likely forms)
constexpr insn_t Bc1f(unsigned cc, int32_t off)  { return IType(op_cop1, cop1_bc, (cc & 7) << 2 | 0, off); }
constexpr insn_t Bc1t(unsigned cc, int32_t off)  { return IType(op_cop1, cop1_bc, (cc & 7) << 2 | 1, off); }
constexpr insn_t Bc1fl(unsigned cc, int32_t off) { return IType(op_cop1, cop1_bc, (cc & 7) << 2 | 2, off); }
constexpr insn_t Bc1tl(unsigned cc, int32_t off) { return IType(op_cop1, cop1_bc, (cc & 7) << 2 | 3, off); }

// Branch offset field, read and rewritten (Label patching)
constexpr int32_t BranchOffset(insn_t insn) { return (int32_t)(int16_t)(insn & 0xffff); }
constexpr insn_t PatchBranchOffset(insn_t insn, int32_t off) { return (insn & 0xffff0000u) | ((uint32_t)off & 0xffff); }
constexpr bool IsJType(insn_t insn) { return (insn >> 26) == op_j || (insn >> 26) == op_jal; }

// ---------------------------------------------------------------------------
// Traps, sync, misc

#define MIPS_TRR(name, fn) \
  constexpr insn_t name(unsigned rs, unsigned rt, unsigned code = 0) { return Special(rs, rt, (code >> 5) & 0x1f, code & 0x1f, fn); }
MIPS_TRR(Teq,  fn_teq)
MIPS_TRR(Tne,  fn_tne)
MIPS_TRR(Tge,  fn_tge)
MIPS_TRR(Tgeu, fn_tgeu)
MIPS_TRR(Tlt,  fn_tlt)
MIPS_TRR(Tltu, fn_tltu)
#undef MIPS_TRR
constexpr insn_t Teqi(unsigned rs, int32_t imm) { return IType(op_regimm, rs, ri_teqi, imm); }
constexpr insn_t Tnei(unsigned rs, int32_t imm) { return IType(op_regimm, rs, ri_tnei, imm); }

// break: the code goes in bits 25..16, where GNU as puts it and the kernel reads it (GCC's
// divide-by-zero check is "break 7", 0x0007000d, delivered as SIGFPE).
constexpr insn_t Break(unsigned code = 0) { return (insn_t)((code & 0x3ff) << 16 | fn_break); }
constexpr insn_t Syscall(unsigned code = 0) { return (insn_t)((code & 0xfffff) << 6 | fn_syscall); }
constexpr insn_t Sync()    { return Special(0, 0, 0, 0, fn_sync); }
constexpr insn_t Nop()     { return 0; }

// ---------------------------------------------------------------------------
// FP (COP1)

constexpr insn_t Cop1(unsigned fmt, unsigned ft, unsigned fs, unsigned fd, unsigned fn) {
  return RType(op_cop1, fmt, ft, fs, fd, fn);
}
// Moves between GPR rt and FPR fs; control registers
constexpr insn_t Mfc1(unsigned rt, unsigned fs)  { return Cop1(cop1_mf, rt, fs, 0, 0); }
constexpr insn_t Dmfc1(unsigned rt, unsigned fs) { return Cop1(cop1_dmf, rt, fs, 0, 0); }
constexpr insn_t Mtc1(unsigned rt, unsigned fs)  { return Cop1(cop1_mt, rt, fs, 0, 0); }
constexpr insn_t Dmtc1(unsigned rt, unsigned fs) { return Cop1(cop1_dmt, rt, fs, 0, 0); }
constexpr insn_t Cfc1(unsigned rt, unsigned fs)  { return Cop1(cop1_cf, rt, fs, 0, 0); }
constexpr insn_t Ctc1(unsigned rt, unsigned fs)  { return Cop1(cop1_ct, rt, fs, 0, 0); }

// Three-operand arithmetic: fd = fs op ft
#define MIPS_F3(name, fmt, fn) \
  constexpr insn_t name(unsigned fd, unsigned fs, unsigned ft) { return Cop1(fmt, ft, fs, fd, fn); }
MIPS_F3(AddS, fmt_s, ff_add)  MIPS_F3(AddD, fmt_d, ff_add)
MIPS_F3(SubS, fmt_s, ff_sub)  MIPS_F3(SubD, fmt_d, ff_sub)
MIPS_F3(MulS, fmt_s, ff_mul)  MIPS_F3(MulD, fmt_d, ff_mul)
MIPS_F3(DivS, fmt_s, ff_div)  MIPS_F3(DivD, fmt_d, ff_div)
#undef MIPS_F3

// Two-operand: fd = op fs
#define MIPS_F2(name, fmt, fn) \
  constexpr insn_t name(unsigned fd, unsigned fs) { return Cop1(fmt, 0, fs, fd, fn); }
MIPS_F2(SqrtS, fmt_s, ff_sqrt)  MIPS_F2(SqrtD, fmt_d, ff_sqrt)
MIPS_F2(AbsS,  fmt_s, ff_abs)   MIPS_F2(AbsD,  fmt_d, ff_abs)
MIPS_F2(MovS,  fmt_s, ff_mov)   MIPS_F2(MovD,  fmt_d, ff_mov)
MIPS_F2(NegS,  fmt_s, ff_neg)   MIPS_F2(NegD,  fmt_d, ff_neg)
MIPS_F2(TruncWS, fmt_s, ff_trunc_w)  MIPS_F2(TruncWD, fmt_d, ff_trunc_w)
MIPS_F2(TruncLS, fmt_s, ff_trunc_l)  MIPS_F2(TruncLD, fmt_d, ff_trunc_l)
MIPS_F2(RoundLD, fmt_d, ff_round_l)  MIPS_F2(FloorLD, fmt_d, ff_floor_l)  MIPS_F2(CeilLD, fmt_d, ff_ceil_l)
MIPS_F2(CvtSD, fmt_d, ff_cvt_s)  MIPS_F2(CvtSW, fmt_w, ff_cvt_s)  MIPS_F2(CvtSL, fmt_l, ff_cvt_s)
MIPS_F2(CvtDS, fmt_s, ff_cvt_d)  MIPS_F2(CvtDW, fmt_w, ff_cvt_d)  MIPS_F2(CvtDL, fmt_l, ff_cvt_d)
MIPS_F2(CvtWS, fmt_s, ff_cvt_w)  MIPS_F2(CvtWD, fmt_d, ff_cvt_w)
MIPS_F2(CvtLS, fmt_s, ff_cvt_l)  MIPS_F2(CvtLD, fmt_d, ff_cvt_l)
#undef MIPS_F2

// c.cond.fmt fs, ft -> FCC[cc]
constexpr insn_t CmpS(FCond cond, unsigned fs, unsigned ft, unsigned cc = 0) { return Cop1(fmt_s, ft, fs, (cc & 7) << 2, ff_c + cond); }
constexpr insn_t CmpD(FCond cond, unsigned fs, unsigned ft, unsigned cc = 0) { return Cop1(fmt_d, ft, fs, (cc & 7) << 2, ff_c + cond); }

// FP conditional moves: on FCC[cc] (movf/movt.fmt), or on a GPR (movz/movn.fmt)
constexpr insn_t MovfD(unsigned fd, unsigned fs, unsigned cc) { return Cop1(fmt_d, (cc & 7) << 2 | 0, fs, fd, ff_movcf); }
constexpr insn_t MovtD(unsigned fd, unsigned fs, unsigned cc) { return Cop1(fmt_d, (cc & 7) << 2 | 1, fs, fd, ff_movcf); }
constexpr insn_t MovfS(unsigned fd, unsigned fs, unsigned cc) { return Cop1(fmt_s, (cc & 7) << 2 | 0, fs, fd, ff_movcf); }
constexpr insn_t MovtS(unsigned fd, unsigned fs, unsigned cc) { return Cop1(fmt_s, (cc & 7) << 2 | 1, fs, fd, ff_movcf); }
constexpr insn_t MovzD(unsigned fd, unsigned fs, unsigned rt) { return Cop1(fmt_d, rt, fs, fd, ff_movz); }
constexpr insn_t MovnD(unsigned fd, unsigned fs, unsigned rt) { return Cop1(fmt_d, rt, fs, fd, ff_movn); }

} // namespace mips

#endif // CPU_MIPS_ASSEMBLER_MIPS_CORE_HPP
