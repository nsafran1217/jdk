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
  if (L.is_bound()) {
    set_last_Java_frame(last_java_sp, last_java_fp, code()->insts()->start() + L.loc_pos(), tmp);
    return;
  }
  // The li48 is patched with the label's address when it binds (Assembler::patch_branch).
  L.add_patch_at(code(), locator());
  li48(tmp, (int64_t)(uintptr_t)pc());
  sd(tmp, Address(xthread, in_bytes(JavaThread::frame_anchor_offset() + JavaFrameAnchor::last_Java_pc_offset())));
  set_last_Java_frame(last_java_sp, last_java_fp, (address)nullptr, tmp);
}

void MacroAssembler::reset_last_Java_frame(bool clear_fp) {
  sd(zr, Address(xthread, JavaThread::last_Java_sp_offset()));
  if (clear_fp) {
    sd(zr, Address(xthread, JavaThread::last_Java_fp_offset()));
  }
  sd(zr, Address(xthread, JavaThread::last_Java_pc_offset()));
}

// ---- calls into the VM ------------------------------------------------------------------
//
// riscv's protocol: c_rarg0 = thread, the frame anchor records sp, fp and the call's return
// address, and on return a pending exception goes to StubRoutines::forward_exception_entry.

static void pass_arg0(MacroAssembler* masm, Register arg) { if (c_rarg0 != arg) masm->mov(c_rarg0, arg); }
static void pass_arg1(MacroAssembler* masm, Register arg) { if (c_rarg1 != arg) masm->mov(c_rarg1, arg); }
static void pass_arg2(MacroAssembler* masm, Register arg) { if (c_rarg2 != arg) masm->mov(c_rarg2, arg); }
static void pass_arg3(MacroAssembler* masm, Register arg) { if (c_rarg3 != arg) masm->mov(c_rarg3, arg); }

void MacroAssembler::call_VM_helper(Register oop_result, address entry_point, int number_of_arguments, bool check_exceptions) {
  call_VM_base(oop_result, noreg, noreg, entry_point, number_of_arguments, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, address entry_point, bool check_exceptions) {
  call_VM_helper(oop_result, entry_point, 0, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, address entry_point, Register arg_1, bool check_exceptions) {
  pass_arg1(this, arg_1);
  call_VM_helper(oop_result, entry_point, 1, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, address entry_point, Register arg_1, Register arg_2, bool check_exceptions) {
  assert_different_registers(arg_1, c_rarg2);
  pass_arg2(this, arg_2);
  pass_arg1(this, arg_1);
  call_VM_helper(oop_result, entry_point, 2, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, address entry_point, Register arg_1, Register arg_2, Register arg_3, bool check_exceptions) {
  assert_different_registers(arg_1, c_rarg2, c_rarg3);
  assert_different_registers(arg_2, c_rarg3);
  pass_arg3(this, arg_3);
  pass_arg2(this, arg_2);
  pass_arg1(this, arg_1);
  call_VM_helper(oop_result, entry_point, 3, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, int number_of_arguments, bool check_exceptions) {
  call_VM_base(oop_result, xthread, last_java_sp, entry_point, number_of_arguments, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, bool check_exceptions) {
  pass_arg1(this, arg_1);
  call_VM(oop_result, last_java_sp, entry_point, 1, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, Register arg_2, bool check_exceptions) {
  assert_different_registers(arg_1, c_rarg2);
  pass_arg2(this, arg_2);
  pass_arg1(this, arg_1);
  call_VM(oop_result, last_java_sp, entry_point, 2, check_exceptions);
}

void MacroAssembler::call_VM(Register oop_result, Register last_java_sp, address entry_point, Register arg_1, Register arg_2, Register arg_3, bool check_exceptions) {
  assert_different_registers(arg_1, c_rarg2, c_rarg3);
  assert_different_registers(arg_2, c_rarg3);
  pass_arg3(this, arg_3);
  pass_arg2(this, arg_2);
  pass_arg1(this, arg_1);
  call_VM(oop_result, last_java_sp, entry_point, 3, check_exceptions);
}

void MacroAssembler::call_VM_base(Register oop_result, Register java_thread, Register last_java_sp,
                                  address entry_point, int number_of_arguments, bool check_exceptions) {
  if (!java_thread->is_valid()) {
    java_thread = xthread;
  }
  if (!last_java_sp->is_valid()) {
    last_java_sp = esp;
  }
  assert(number_of_arguments >= 0, "cannot have negative number of arguments");
  assert(java_thread == xthread, "unexpected register");
  assert(java_thread != oop_result, "cannot use the same register for java_thread & oop_result");
  assert(last_java_sp != fp, "cannot use fp for last_java_sp");

  // the thread becomes the first argument of the C function
  mov(c_rarg0, java_thread);

  // set last Java frame before call; its pc is the call's return address
  Label l;
  set_last_Java_frame(last_java_sp, fp, l, t0);

  MacroAssembler::call_VM_leaf_base(entry_point, number_of_arguments, &l);

  // reset last Java frame; only the interpreter should have to clear fp
  reset_last_Java_frame(true);

  check_and_handle_popframe(java_thread);
  check_and_handle_earlyret(java_thread);

  if (check_exceptions) {
    Label ok;
    ld(t0, Address(java_thread, in_bytes(Thread::pending_exception_offset())));
    beqz(t0, ok);
    far_jump(StubRoutines::forward_exception_entry());
    bind(ok);
  }

  if (oop_result->is_valid()) {
    get_vm_result_oop(oop_result, java_thread);
  }
}

// N64 has no argument home area, so a leaf call needs no stack adjustment. Everything the
// VM keeps across calls is in callee-saved registers ($s0-$s7).
void MacroAssembler::call_VM_leaf_base(address entry_point, int number_of_arguments, Label* retaddr) {
  call_c(entry_point);
  if (retaddr != nullptr) {
    bind(*retaddr);
  }
}

void MacroAssembler::call_VM_leaf(address entry_point, int number_of_arguments) {
  call_VM_leaf_base(entry_point, number_of_arguments);
}

void MacroAssembler::call_VM_leaf(address entry_point, Register arg_0) {
  pass_arg0(this, arg_0);
  call_VM_leaf_base(entry_point, 1);
}

void MacroAssembler::call_VM_leaf(address entry_point, Register arg_0, Register arg_1) {
  assert_different_registers(arg_1, c_rarg0);
  pass_arg0(this, arg_0);
  pass_arg1(this, arg_1);
  call_VM_leaf_base(entry_point, 2);
}

void MacroAssembler::call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2) {
  assert_different_registers(arg_1, c_rarg0);
  assert_different_registers(arg_2, c_rarg0, c_rarg1);
  pass_arg0(this, arg_0);
  pass_arg1(this, arg_1);
  pass_arg2(this, arg_2);
  call_VM_leaf_base(entry_point, 3);
}

void MacroAssembler::super_call_VM_leaf(address entry_point) {
  MacroAssembler::call_VM_leaf_base(entry_point, 0);
}

void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0) {
  pass_arg0(this, arg_0);
  MacroAssembler::call_VM_leaf_base(entry_point, 1);
}

void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1) {
  assert_different_registers(arg_0, c_rarg1);
  pass_arg1(this, arg_1);
  pass_arg0(this, arg_0);
  MacroAssembler::call_VM_leaf_base(entry_point, 2);
}

void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2) {
  assert_different_registers(arg_0, c_rarg1, c_rarg2);
  assert_different_registers(arg_1, c_rarg2);
  pass_arg2(this, arg_2);
  pass_arg1(this, arg_1);
  pass_arg0(this, arg_0);
  MacroAssembler::call_VM_leaf_base(entry_point, 3);
}

void MacroAssembler::super_call_VM_leaf(address entry_point, Register arg_0, Register arg_1, Register arg_2, Register arg_3) {
  assert_different_registers(arg_0, c_rarg1, c_rarg2, c_rarg3);
  assert_different_registers(arg_1, c_rarg2, c_rarg3);
  assert_different_registers(arg_2, c_rarg3);
  pass_arg3(this, arg_3);
  pass_arg2(this, arg_2);
  pass_arg1(this, arg_1);
  pass_arg0(this, arg_0);
  MacroAssembler::call_VM_leaf_base(entry_point, 4);
}

void MacroAssembler::get_vm_result_oop(Register oop_result, Register java_thread) {
  ld(oop_result, Address(java_thread, JavaThread::vm_result_oop_offset()));
  sd(zr, Address(java_thread, JavaThread::vm_result_oop_offset()));
  verify_oop_msg(oop_result, "broken oop in call_VM_base");
}

void MacroAssembler::get_vm_result_metadata(Register metadata_result, Register java_thread) {
  ld(metadata_result, Address(java_thread, JavaThread::vm_result_metadata_offset()));
  sd(zr, Address(java_thread, JavaThread::vm_result_metadata_offset()));
}

void MacroAssembler::check_pending_exception() {
  Label ok;
  ld(t0, Address(xthread, in_bytes(Thread::pending_exception_offset())));
  beqz(t0, ok);
  far_jump(StubRoutines::forward_exception_entry());
  bind(ok);
}

void MacroAssembler::reinit_heapbase() {
  if (UseCompressedOops) {
    li48(xheapbase, (int64_t)(uintptr_t)CompressedOops::base_addr());
    ld(xheapbase, Address(xheapbase, 0));
  }
}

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

// ---- riscv's helper vocabulary (macroAssembler_mips.hpp) ----------------------------------

void MacroAssembler::la(Register rd, Label& L) {
  if (L.is_bound()) {
    li48(rd, (int64_t)(uintptr_t)(code()->insts()->start() + L.loc_pos()));
  } else {
    // patched when L binds (Assembler::patch_branch handles li48)
    L.add_patch_at(code(), locator());
    li48(rd, (int64_t)(uintptr_t)pc());
  }
}

#define MIPS_LOGIC_IMM(name, regform)                                     \
  void MacroAssembler::name(Register rd, Register rs, int64_t imm) {      \
    if (is_uimm16(imm)) {                                                 \
      Assembler::name(rd, rs, imm);                                       \
    } else {                                                              \
      assert(rs != rscratch, #name " uses $at");                          \
      li(rscratch, imm);                                                  \
      regform(rd, rs, rscratch);                                          \
    }                                                                     \
  }
MIPS_LOGIC_IMM(andi, and_)
MIPS_LOGIC_IMM(ori,  or_)
MIPS_LOGIC_IMM(xori, xor_)
#undef MIPS_LOGIC_IMM

// riscv's layout: the registers in ascending order from the new stack top, padded to an
// even count so the stack stays 16-byte aligned.
int MacroAssembler::push_reg(RegSet regset, Register stack) {
  int count = regset.size();
  if (count == 0) {
    return 0;
  }
  int offset = is_even(count) ? 0 : wordSize;
  add_imm(stack, stack, -(count * wordSize + offset));
  int i = 0;
  for (RegSetIterator<Register> it = regset.begin(); *it != noreg; ++it, ++i) {
    sd(*it, Address(stack, offset + i * wordSize));
  }
  return count;
}

int MacroAssembler::pop_reg(RegSet regset, Register stack) {
  int count = regset.size();
  if (count == 0) {
    return 0;
  }
  int offset = is_even(count) ? 0 : wordSize;
  int i = 0;
  for (RegSetIterator<Register> it = regset.begin(); *it != noreg; ++it, ++i) {
    ld(*it, Address(stack, offset + i * wordSize));
  }
  add_imm(stack, stack, count * wordSize + offset);
  return count;
}

// Java f2i/d2i/f2l/d2l. MIPS trunc returns the largest positive integer for every invalid
// input (NaN, either overflow); Java wants NaN -> 0 and negative overflow -> MIN_VALUE.
void MacroAssembler::fcvt_w_s_safe(Register rd, FloatRegister fs, Register tmp) {
  Label done, not_nan;
  trunc_w_s(fscratch, fs);
  mfc1(rd, fscratch);
  li(tmp, max_jint);
  bne(rd, tmp, done);
  c_s(mips::fc_un, fs, fs);
  bc1f(not_nan);
  mov(rd, zr);
  b(done);
  bind(not_nan);
  mtc1(zr, fscratch);
  c_s(mips::fc_olt, fs, fscratch);
  bc1f(done);
  li(rd, min_jint);
  bind(done);
}

void MacroAssembler::fcvt_w_d_safe(Register rd, FloatRegister fs, Register tmp) {
  Label done, not_nan;
  trunc_w_d(fscratch, fs);
  mfc1(rd, fscratch);
  li(tmp, max_jint);
  bne(rd, tmp, done);
  c_d(mips::fc_un, fs, fs);
  bc1f(not_nan);
  mov(rd, zr);
  b(done);
  bind(not_nan);
  dmtc1(zr, fscratch);
  c_d(mips::fc_olt, fs, fscratch);
  bc1f(done);
  li(rd, min_jint);
  bind(done);
}

void MacroAssembler::fcvt_l_s_safe(Register rd, FloatRegister fs, Register tmp) {
  Label done, not_nan;
  trunc_l_s(fscratch, fs);
  dmfc1(rd, fscratch);
  li(tmp, max_jlong);
  bne(rd, tmp, done);
  c_s(mips::fc_un, fs, fs);
  bc1f(not_nan);
  mov(rd, zr);
  b(done);
  bind(not_nan);
  mtc1(zr, fscratch);
  c_s(mips::fc_olt, fs, fscratch);
  bc1f(done);
  li(rd, min_jlong);
  bind(done);
}

void MacroAssembler::fcvt_l_d_safe(Register rd, FloatRegister fs, Register tmp) {
  Label done, not_nan;
  trunc_l_d(fscratch, fs);
  dmfc1(rd, fscratch);
  li(tmp, max_jlong);
  bne(rd, tmp, done);
  c_d(mips::fc_un, fs, fs);
  bc1f(not_nan);
  mov(rd, zr);
  b(done);
  bind(not_nan);
  dmtc1(zr, fscratch);
  c_d(mips::fc_olt, fs, fscratch);
  bc1f(done);
  li(rd, min_jlong);
  bind(done);
}

void MacroAssembler::float_compare(Register result, FloatRegister a, FloatRegister b, int unordered_result) {
  Label done;
  c_s(mips::fc_eq, a, b);
  mov(result, zr);
  bc1t(done);
  c_s(mips::fc_olt, a, b);
  li(result, -1);
  bc1t(done);
  c_s(mips::fc_olt, b, a);
  li(result, 1);
  bc1t(done);
  li(result, unordered_result);
  bind(done);
}

void MacroAssembler::double_compare(Register result, FloatRegister a, FloatRegister b, int unordered_result) {
  Label done;
  c_d(mips::fc_eq, a, b);
  mov(result, zr);
  bc1t(done);
  c_d(mips::fc_olt, a, b);
  li(result, -1);
  bc1t(done);
  c_d(mips::fc_olt, b, a);
  li(result, 1);
  bc1t(done);
  li(result, unordered_result);
  bind(done);
}

void MacroAssembler::cmp_l2i(Register dst, Register src1, Register src2, Register tmp) {
  assert_different_registers(tmp, src1, src2);
  slt(tmp, src1, src2);
  slt(dst, src2, src1);
  dsubu(dst, dst, tmp);
}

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
