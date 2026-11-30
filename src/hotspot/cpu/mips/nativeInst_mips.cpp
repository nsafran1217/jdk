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


#include "asm/macroAssembler.hpp"
#include "code/codeCache.hpp"
#include "code/compiledIC.hpp"
#include "nativeInst_mips.hpp"
#include "runtime/atomic.hpp"
#include "oops/oop.inline.hpp"
#include "runtime/handles.hpp"
#include "runtime/orderAccess.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubRoutines.hpp"
#include "utilities/ostream.hpp"

// li48: lui rd,a; ori rd,rd,b; dsll rd,rd,16; ori rd,rd,c (macroAssembler_mips.cpp).
static bool is_li48_at(const mips::insn_t* p) {
  unsigned rd = (p[0] >> 16) & 0x1f;
  return (p[0] >> 26) == mips::op_lui && ((p[0] >> 21) & 0x1f) == 0 &&
         (p[1] >> 26) == mips::op_ori && ((p[1] >> 21) & 0x1f) == rd && ((p[1] >> 16) & 0x1f) == rd &&
         p[2] == mips::Dsll(rd, rd, 16) &&
         (p[3] >> 26) == mips::op_ori && ((p[3] >> 21) & 0x1f) == rd && ((p[3] >> 16) & 0x1f) == rd;
}

bool NativeInstruction::is_li48() const {
  return is_li48_at((const mips::insn_t*)addr_at(0));
}

int64_t NativeInstruction::li48_value(int offset) const {
  const mips::insn_t* p = (const mips::insn_t*)addr_at(offset);
  assert(is_li48_at(p), "not an li48 sequence at " PTR_FORMAT, p2i(p));
  int64_t hi = (int16_t)(p[0] & 0xffff);        // lui sign-extends
  return (hi << 32) | (int64_t)(p[1] & 0xffff) << 16 | (int64_t)(p[3] & 0xffff);
}

void NativeInstruction::set_li48_value(int offset, int64_t v) {
  mips::insn_t* p = (mips::insn_t*)addr_at(offset);
  assert(is_li48_at(p), "not an li48 sequence at " PTR_FORMAT, p2i(p));
  guarantee(v == ((v << 16) >> 16), "value does not fit 48 bits");
  p[0] = (p[0] & 0xffff0000u) | (mips::insn_t)((v >> 32) & 0xffff);
  p[1] = (p[1] & 0xffff0000u) | (mips::insn_t)((v >> 16) & 0xffff);
  p[3] = (p[3] & 0xffff0000u) | (mips::insn_t)(v & 0xffff);
  // Always flush here: the relocation code (relocInfo_mips.cpp pd_set_data_value, run by
  // nmethod::fix_oop_relocations at install and after every GC that moves objects) patches
  // installed code without flushing, and on the R10000 family the old li48 would keep
  // executing (biggreen: wrong values on first calls, stale oops). iris has no I-cache.
  ICache::invalidate_range((address)p, 4 * NativeInstruction::instruction_size);
}

bool NativeInstruction::is_call() const { return NativeCall::is_at(addr_at(0)); }

bool NativeInstruction::is_jump() const {
  const mips::insn_t* p = (const mips::insn_t*)addr_at(0);
  return is_li48_at(p) && ((p[0] >> 16) & 0x1f) == (unsigned)rscratch->encoding() &&
         p[4] == mips::Jr(rscratch->encoding()) && p[5] == mips::Nop();
}

// MacroAssembler::read_polling_page: lwu $zero, offset(base).
bool NativeInstruction::is_safepoint_poll() const {
  mips::insn_t insn = *(const mips::insn_t*)addr_at(0);
  return (insn >> 26) == mips::op_lwu && ((insn >> 16) & 0x1f) == 0;
}

// ---- NativeMovConstReg

void NativeMovConstReg::set_data(intptr_t x) {
  set_li48_value(0, (int64_t)x);
  ICache::invalidate_range(instruction_address(), instruction_size);
}

void NativeMovConstReg::verify() {
  guarantee(is_li48(), "not a NativeMovConstReg at " PTR_FORMAT, p2i(addr_at(0)));
}

void NativeMovConstReg::print() {
  tty->print_cr(PTR_FORMAT ": li48 " INTPTR_FORMAT, p2i(instruction_address()), data());
}

// ---- NativeCall: bal 1f; nop; .dword dest; 1: ld $t9,0($ra); jalr $t9; nop

bool NativeCall::is_at(address addr) {
  const mips::insn_t* p = (const mips::insn_t*)addr;
  return p[0] == mips::Bgezal(0, 3) && p[1] == mips::Nop() &&
         p[4] == mips::Ld(rcall->encoding(), ra->encoding(), 0) &&
         p[5] == mips::Jalr(ra->encoding(), rcall->encoding()) && p[6] == mips::Nop();
}

// One aligned 64-bit store: atomic for threads running the call, and data, not code, so no
// I-cache flush.
void NativeCall::set_destination(address dest) {
  verify_alignment();
  Atomic::store((address*)addr_at(data_offset), dest);
}

void NativeCall::verify() {
  guarantee(is_at(addr_at(0)), "not a NativeCall at " PTR_FORMAT, p2i(addr_at(0)));
}

void NativeCall::print() {
  tty->print_cr(PTR_FORMAT ": call " PTR_FORMAT, p2i(instruction_address()), p2i(destination()));
}

// ---- li48 call: li48 $t9; jalr $t9; nop

bool NativeLi48Call::is_at(address addr) {
  const mips::insn_t* p = (const mips::insn_t*)addr;
  return is_li48_at(p) && ((p[0] >> 16) & 0x1f) == (unsigned)rcall->encoding() &&
         p[4] == mips::Jalr(ra->encoding(), rcall->encoding()) && p[5] == mips::Nop();
}

// ---- NativeJump: li48 $at; jr $at; nop

void NativeJump::set_jump_destination(address dest) {
  set_li48_value(0, (int64_t)dest);
  ICache::invalidate_range(instruction_address(), instruction_size);
}

// nmethod::make_not_entrant: the verified entry's first instruction becomes a "break"
// (one aligned word store, so atomic), and the signal handler sends the thread to dest
// (handle_wrong_method). A branch would need the delay slot as well: two words.
void NativeJump::patch_verified_entry(address entry, address verified_entry, address dest) {
  assert(dest == SharedRuntime::get_handle_wrong_method_stub(), "expected fixed destination of patch");
  NativeIllegalInstruction::insert(verified_entry);
}

void NativeJump::verify() {
  guarantee(is_jump(), "not a NativeJump at " PTR_FORMAT, p2i(addr_at(0)));
}

void NativeGeneralJump::insert_unconditional(address code_pos, address entry) {
  CodeBuffer cb(code_pos, NativeJump::instruction_size + 1);
  MacroAssembler a(&cb);
  a.far_jump(entry);
  ICache::invalidate_range(code_pos, NativeJump::instruction_size);
}

void NativeGeneralJump::replace_mt_safe(address instr_addr, address code_buffer) {
  Unimplemented();
}

// ---- the rest

int NativeMovRegMem::offset() const {
  Unimplemented();
  return 0;
}

void NativeMovRegMem::set_offset(int x) {
  Unimplemented();
}

void NativeIllegalInstruction::insert(address code_pos) {
  *(mips::insn_t*)code_pos = mips::Break(mips_break_illegal);
  ICache::invalidate_range(code_pos, NativeInstruction::instruction_size);
}

void NativePostCallNop::make_deopt() {
  NativeDeoptInstruction::insert(addr_at(0));
}

void NativeDeoptInstruction::verify() {
}

void NativeDeoptInstruction::insert(address code_pos) {
  *(mips::insn_t*)code_pos = mips::Break(mips_break_deopt);
  ICache::invalidate_range(code_pos, NativeInstruction::instruction_size);
}
