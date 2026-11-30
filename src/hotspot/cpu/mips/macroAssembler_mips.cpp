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


#include "asm/assembler.hpp"
#include "asm/assembler.inline.hpp"
#include "code/nativeInst.hpp"
#include "code/relocInfo.hpp"
#include "macroAssembler_mips.hpp"
#include "memory/resourceArea.hpp"
#include "oops/compressedKlass.inline.hpp"
#include "runtime/frame.inline.hpp"
#include "runtime/javaThread.hpp"
#include "runtime/os.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubRoutines.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/powerOfTwo.hpp"

// ---- immediates ------------------------------------------------------------

void MacroAssembler::li(Register dst, int64_t imm) {
  if (is_simm16(imm)) {
    daddiu(dst, zr, imm);
  } else if (is_uimm16(imm)) {
    ori(dst, zr, imm);
  } else if (imm == (int64_t)(int32_t)imm) {
    // lui sign-extends bit 31, so any 32-bit signed value takes lui + ori.
    lui(dst, (imm >> 16) & 0xffff);
    if ((imm & 0xffff) != 0) {
      ori(dst, dst, imm & 0xffff);
    }
  } else if (imm == ((imm << 16) >> 16)) {
    li48(dst, imm);
  } else {
    // Upper 32 bits, then two 16-bit steps.
    li(dst, imm >> 32);
    dsll(dst, dst, 16);
    if (((imm >> 16) & 0xffff) != 0) ori(dst, dst, (imm >> 16) & 0xffff);
    dsll(dst, dst, 16);
    if ((imm & 0xffff) != 0) ori(dst, dst, imm & 0xffff);
  }
}

void MacroAssembler::li48(Register dst, int64_t imm) {
  guarantee(imm == ((imm << 16) >> 16), "li48: value does not fit 48 bits");
  lui(dst, (imm >> 32) & 0xffff);
  ori(dst, dst, (imm >> 16) & 0xffff);
  dsll(dst, dst, 16);
  ori(dst, dst, imm & 0xffff);
}

void MacroAssembler::mov_metadata(Register dst, Metadata* obj) {
  int index = oop_recorder()->find_index(obj);
  RelocationHolder rspec = metadata_Relocation::spec(index);
  relocate(rspec);
  li48(dst, (int64_t)(uintptr_t)obj);
}

void MacroAssembler::movoop(Register dst, jobject obj) {
  Unimplemented();
}

void MacroAssembler::add_imm(Register dst, Register src, int64_t imm) {
  if (is_simm16(imm)) {
    daddiu(dst, src, imm);
  } else {
    assert(src != rscratch, "add_imm uses $at");
    li(rscratch, imm);
    daddu(dst, src, rscratch);
  }
}

void MacroAssembler::addw_imm(Register dst, Register src, int64_t imm) {
  if (is_simm16(imm)) {
    addiu(dst, src, imm);
  } else {
    assert(src != rscratch, "addw_imm uses $at");
    li(rscratch, imm);
    addu(dst, src, rscratch);
  }
}

Address MacroAssembler::legitimize(const Address& adr) {
  if (adr.getMode() == Address::literal) {
    relocate(adr.rspec());
    li48(rscratch, (int64_t)(uintptr_t)adr.target());
    return Address(rscratch, 0);
  }
  if (adr.has_simm16_offset()) {
    return adr;
  }
  assert(adr.base() != rscratch, "legitimize uses $at");
  li(rscratch, adr.offset());
  daddu(rscratch, rscratch, adr.base());
  return Address(rscratch, 0);
}

void MacroAssembler::lea(Register dst, const Address& adr) {
  if (adr.getMode() == Address::literal) {
    relocate(adr.rspec());
    li48(dst, (int64_t)(uintptr_t)adr.target());
  } else {
    add_imm(dst, adr.base(), adr.offset());
  }
}

void MacroAssembler::load_sized_value(Register dst, Address src, size_t size_in_bytes, bool is_signed) {
  Address a = legitimize(src);
  switch (size_in_bytes) {
    case 8: ld(dst, a); break;
    case 4: is_signed ? lw(dst, a) : lwu(dst, a); break;
    case 2: is_signed ? lh(dst, a) : lhu(dst, a); break;
    case 1: is_signed ? lb(dst, a) : lbu(dst, a); break;
    default: ShouldNotReachHere();
  }
}

void MacroAssembler::store_sized_value(Address dst, Register src, size_t size_in_bytes) {
  Address a = legitimize(dst);
  switch (size_in_bytes) {
    case 8: sd(src, a); break;
    case 4: sw(src, a); break;
    case 2: sh(src, a); break;
    case 1: sb(src, a); break;
    default: ShouldNotReachHere();
  }
}

// ---- calls and jumps ----------------------------------------------------------

void MacroAssembler::call_c(address entry) {
  li48(rcall, (int64_t)(uintptr_t)entry);
  jalr(rcall);
}

void MacroAssembler::call_c(Register entry) {
  mov(rcall, entry);
  jalr(rcall);
}

// The NativeCall shape: li48 $t9; jalr $t9; nop.
void MacroAssembler::far_call(address entry) {
  li48(rcall, (int64_t)(uintptr_t)entry);
  jalr(rcall);
}

// The NativeJump shape: li48 $at; jr $at; nop.
void MacroAssembler::far_jump(address entry) {
  li48(rscratch, (int64_t)(uintptr_t)entry);
  jr(rscratch);
}

// ---- frames ---------------------------------------------------------------------

// riscv's linkage: ra at caller_sp[-1], fp at caller_sp[-2], fp = caller's sp.
void MacroAssembler::enter() {
  daddiu(sp, sp, -2 * wordSize);
  sd(ra, Address(sp, wordSize));
  sd(fp, Address(sp, 0));
  daddiu(fp, sp, 2 * wordSize);
}

// IRIX builds signal frames directly below sp (no red zone): load everything from the
// frame before sp moves up past it.
void MacroAssembler::leave() {
  ld(ra, Address(fp, -wordSize));
  mov(rscratch, fp);
  ld(fp, Address(fp, -2 * wordSize));
  mov(sp, rscratch);
}

// ---- the thread's frame anchor ------------------------------------------------------

void MacroAssembler::set_last_Java_frame(Register last_java_sp, Register last_java_fp,
                                         address last_java_pc, Register tmp) {
  if (last_java_pc != nullptr) {
    li48(tmp, (int64_t)(uintptr_t)last_java_pc);
    sd(tmp, Address(xthread, in_bytes(JavaThread::frame_anchor_offset() + JavaFrameAnchor::last_Java_pc_offset())));
  }
  if (last_java_fp != noreg) {
    sd(last_java_fp, Address(xthread, JavaThread::last_Java_fp_offset()));
  }
  if (last_java_sp == noreg) {
    last_java_sp = sp;
  }
  // last_Java_sp last: it makes the anchor walkable.
  sd(last_java_sp, Address(xthread, JavaThread::last_Java_sp_offset()));
}

void MacroAssembler::set_last_Java_frame(Register last_java_sp, Register last_java_fp,
                                         Label& L, Register tmp) {
  guarantee(L.is_bound(), "set_last_Java_frame: the pc label must be bound");
  set_last_Java_frame(last_java_sp, last_java_fp, code()->insts()->start() + L.loc_pos(), tmp);
}

void MacroAssembler::reset_last_Java_frame(bool clear_fp) {
  sd(zr, Address(xthread, JavaThread::last_Java_sp_offset()));
  if (clear_fp) {
    sd(zr, Address(xthread, JavaThread::last_Java_fp_offset()));
  }
  sd(zr, Address(xthread, JavaThread::last_Java_pc_offset()));
}

// ---- calls into the VM (M1-2) ---------------------------------------------------------

void MacroAssembler::call_VM(Register oop_result, address entry_point, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, address entry_point, Register arg_1, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, address entry_point, Register arg_1, Register arg_2, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, address entry_point, Register arg_1, Register arg_2, Register arg_3, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, int number_of_arguments, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, Register arg_2, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, Register arg_2, Register arg_3, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::get_vm_result_oop(Register oop_result, Register java_thread) { Unimplemented(); }
void MacroAssembler::get_vm_result_metadata(Register metadata_result, Register java_thread) { Unimplemented(); }
void MacroAssembler::super_call_VM_leaf(address entry_point) { Unimplemented(); }
void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0) { Unimplemented(); }
void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1) { Unimplemented(); }
void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2) { Unimplemented(); }
void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2, Register arg_3) { Unimplemented(); }
void MacroAssembler::call_VM_leaf(address entry_point, int number_of_arguments) { Unimplemented(); }
void MacroAssembler::call_VM_leaf(address entry_point, Register arg_0) { Unimplemented(); }
void MacroAssembler::call_VM_leaf(address entry_point, Register arg_0, Register arg_1) { Unimplemented(); }
void MacroAssembler::call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2) { Unimplemented(); }
void MacroAssembler::check_pending_exception() { Unimplemented(); }
void MacroAssembler::call_VM_base(Register oop_result, Register java_thread, Register last_java_sp,
                                  address entry_point, int number_of_arguments, bool check_exceptions) { Unimplemented(); }
void MacroAssembler::call_VM_leaf_base(address entry_point, int number_of_arguments, Label* retaddr) { Unimplemented(); }
void MacroAssembler::call_VM_helper(Register oop_result, address entry_point, int number_of_arguments, bool check_exceptions) { Unimplemented(); }

// ---- stack banging and null checks ----------------------------------------------------

void MacroAssembler::bang_stack_with_offset(int offset) {
  // Stack grows down: touch the word offset bytes below sp.
  assert(offset > 0, "must bang below sp");
  if (is_simm16(-offset)) {
    sd(zr, Address(sp, -offset));
  } else {
    li(rscratch, offset);
    dsubu(rscratch, sp, rscratch);
    sd(zr, Address(rscratch, 0));
  }
}

void MacroAssembler::null_check(Register reg, int offset) {
  if (needs_explicit_null_check(offset)) {
    // Provoke OS null exception if reg is null by accessing M[reg] w/o changing any registers.
    ld(rscratch, Address(reg, 0));
  }
  // Otherwise the access itself faults in the protected first page.
}

// ---- atomics ----------------------------------------------------------------------------

// The R10000 erratum that needs a branch-likely in ll/sc loops (GCC's -mfix-r10000)
// applies to early revisions only; which revisions the target Octanes have is an open
// question (JIT-SCOPE.md).
void MacroAssembler::cmpxchg(Register addr, Register expected, Register new_val, Register result, bool is_long) {
  assert_different_registers(addr, expected, new_val, result, rscratch);
  Label retry, fail, done;
  sync();
  bind(retry);
  if (is_long) lld(rscratch, Address(addr, 0)); else ll(rscratch, Address(addr, 0));
  bne(rscratch, expected, fail);
  mov(result, new_val);
  if (is_long) scd(result, Address(addr, 0)); else sc(result, Address(addr, 0));
  beq(result, zr, retry);
  b(done);
  bind(fail);
  mov(result, zr);
  bind(done);
  sync();
}

// ---- heap and metadata access (M1-2) ------------------------------------------------------

void MacroAssembler::access_load_at(BasicType type, DecoratorSet decorators, Register dst, Address src,
                                    Register tmp1, Register tmp2) { Unimplemented(); }
void MacroAssembler::access_store_at(BasicType type, DecoratorSet decorators, Address dst, Register val,
                                     Register tmp1, Register tmp2, Register tmp3) { Unimplemented(); }
void MacroAssembler::load_heap_oop(Register dst, Address src, Register tmp1, Register tmp2, DecoratorSet decorators) { Unimplemented(); }
void MacroAssembler::load_heap_oop_not_null(Register dst, Address src, Register tmp1, Register tmp2, DecoratorSet decorators) { Unimplemented(); }
void MacroAssembler::store_heap_oop(Address dst, Register val, Register tmp1, Register tmp2, Register tmp3, DecoratorSet decorators) { Unimplemented(); }
void MacroAssembler::store_heap_oop_null(Address dst) { Unimplemented(); }
void MacroAssembler::resolve_oop_handle(Register result, Register tmp1, Register tmp2) { Unimplemented(); }
void MacroAssembler::resolve_jobject(Register value, Register tmp1, Register tmp2) { Unimplemented(); }
void MacroAssembler::load_method_holder(Register holder, Register method) { Unimplemented(); }
void MacroAssembler::load_mirror(Register dst, Register method, Register tmp1, Register tmp2) { Unimplemented(); }
void MacroAssembler::load_klass(Register dst, Register src) { Unimplemented(); }
void MacroAssembler::store_klass(Register dst, Register src) { Unimplemented(); }
void MacroAssembler::store_klass_gap(Register dst, Register src) { Unimplemented(); }
void MacroAssembler::decode_klass_not_null(Register r) { Unimplemented(); }
void MacroAssembler::encode_klass_not_null(Register dst, Register src) { Unimplemented(); }
void MacroAssembler::encode_heap_oop(Register d, Register s) { Unimplemented(); }
void MacroAssembler::decode_heap_oop(Register d, Register s) { Unimplemented(); }
void MacroAssembler::decode_heap_oop_not_null(Register d, Register s) { Unimplemented(); }

// ---- debugging ------------------------------------------------------------------------------

// break 1, then the message's address as an aligned doubleword (the signal handler reads
// it, os_irix_mips.cpp). Never returns.
void MacroAssembler::stop(const char* msg) {
  while ((offset() + instruction_size) % BytesPerLong != 0) {
    nop();
  }
  break_(mips_break_stop);
  emit_int64((int64_t)(uintptr_t)msg);
}

void MacroAssembler::unimplemented(const char* what) {
  const char* buf = nullptr;
  {
    ResourceMark rm;
    stringStream ss;
    ss.print("unimplemented: %s", what);
    buf = code_string(ss.as_string());
  }
  stop(buf);
}

void MacroAssembler::debug64(char* msg, int64_t pc, int64_t regs[]) {
  fatal("DEBUG MESSAGE: %s", msg);
}

int MacroAssembler::ic_check_size() { Unimplemented(); return 0; }
int MacroAssembler::ic_check(int end_alignment) { Unimplemented(); return 0; }

SkipIfEqual::SkipIfEqual(MacroAssembler* masm, const bool* flag_addr, bool value) {
  _masm = masm;
  _masm->li48(rscratch, (int64_t)(uintptr_t)flag_addr);
  _masm->lbu(rscratch, Address(rscratch, 0));
  if (value) {
    _masm->bne(rscratch, zr, _label);
  } else {
    _masm->beq(rscratch, zr, _label);
  }
}

SkipIfEqual::~SkipIfEqual() {
  _masm->bind(_label);
}
