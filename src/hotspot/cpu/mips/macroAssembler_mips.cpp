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
#include "runtime/continuation.hpp"
#include "runtime/lockStack.hpp"
#include "runtime/safepointMechanism.hpp"
#include "interpreter/interpreter.hpp"
#include "oops/klass.inline.hpp"
#include "runtime/objectMonitor.hpp"
#include "utilities/globalDefinitions.hpp"
#include "utilities/powerOfTwo.hpp"

#ifdef PRODUCT
#define BLOCK_COMMENT(str) /* nothing */
#else
#define BLOCK_COMMENT(str) block_comment(str)
#endif
#define STOP(str) stop(str);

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

// Native order is big-endian: byte 0 is the most significant.
void MacroAssembler::load_short_misaligned(Register dst, Address src, Register tmp, bool is_signed, int granularity) {
  assert_different_registers(dst, tmp);
  assert_different_registers(tmp, src.base());
  if (granularity == 2) {
    is_signed ? lh(dst, src) : lhu(dst, src);
    return;
  }
  is_signed ? lb(tmp, src) : lbu(tmp, src);
  slli(tmp, tmp, 8);
  lbu(dst, Address(src.base(), src.offset() + 1));
  daddu(dst, dst, tmp);
}

void MacroAssembler::load_int_misaligned(Register dst, Address src, Register tmp, bool is_signed, int granularity) {
  assert_different_registers(dst, tmp, src.base());
  if (granularity == 4) {
    is_signed ? lw(dst, src) : lwu(dst, src);
    return;
  }
  is_signed ? lb(dst, src) : lbu(dst, src);
  for (int i = 1; i < 4; i++) {
    slli(dst, dst, 8);
    lbu(tmp, Address(src.base(), src.offset() + i));
    daddu(dst, dst, tmp);
  }
}

void MacroAssembler::safepoint_poll(Label& slow_path, bool at_return, bool acquire, bool in_nmethod, Register tmp_reg) {
  ld(tmp_reg, Address(xthread, JavaThread::polling_word_offset()));
  if (acquire) {
    membar(MacroAssembler::LoadLoad | MacroAssembler::LoadStore);
  }
  if (at_return) {
    bgtu(in_nmethod ? sp : fp, tmp_reg, slow_path);
  } else {
    test_bit(tmp_reg, tmp_reg, exact_log2(SafepointMechanism::poll_bit()));
    bnez(tmp_reg, slow_path);
  }
}

Address MacroAssembler::argument_address(RegisterOrConstant arg_slot, int extra_slot_offset) {
  // cf. TemplateTable::prepare_invoke(), if (load_receiver).
  int stackElementSize = Interpreter::stackElementSize;
  int offset = Interpreter::expr_offset_in_bytes(extra_slot_offset + 0);
  if (arg_slot.is_constant()) {
    return Address(esp, arg_slot.as_constant() * stackElementSize + offset);
  } else {
    assert_different_registers(t0, arg_slot.as_register());
    shadd(t0, arg_slot.as_register(), esp, t0, exact_log2(stackElementSize));
    return Address(t0, offset);
  }
}

void MacroAssembler::orptr(Address adr, RegisterOrConstant src, Register tmp1, Register tmp2) {
  ld(tmp1, adr);
  if (src.is_register()) {
    orr(tmp1, tmp1, src.as_register());
  } else {
    assert_different_registers(tmp1, tmp2);
    li(tmp2, src.as_constant());
    orr(tmp1, tmp1, tmp2);
  }
  sd(tmp1, adr);
}

void MacroAssembler::inc_held_monitor_count(Register tmp) {
  Address dst(xthread, JavaThread::held_monitor_count_offset());
  ld(tmp, dst);
  addi(tmp, tmp, 1);
  sd(tmp, dst);
}

void MacroAssembler::dec_held_monitor_count(Register tmp) {
  Address dst(xthread, JavaThread::held_monitor_count_offset());
  ld(tmp, dst);
  addi(tmp, tmp, -1);
  sd(tmp, dst);
}

// Continuations are off on this port (VMContinuations false).
void MacroAssembler::push_cont_fastpath(Register java_thread) {
  if (!Continuations::enabled()) return;
  Unimplemented();
}

void MacroAssembler::pop_cont_fastpath(Register java_thread) {
  if (!Continuations::enabled()) return;
  Unimplemented();
}

void MacroAssembler::cmpxchg(Register addr, Register expected, Register new_val,
                             Assembler::operand_size size, Assembler::Aqrl acquire, Assembler::Aqrl release,
                             Register result, bool result_as_bool) {
  assert(size == int64 || size == int32, "only 32- and 64-bit cmpxchg");
  assert_different_registers(addr, expected, rscratch, rcall);
  assert_different_registers(new_val, rscratch, rcall);
  Label retry, done;
  sync();
  bind(retry);
  if (size == int64) lld(rscratch, Address(addr, 0)); else ll(rscratch, Address(addr, 0));
  bne(rscratch, expected, done);
  mov(rcall, new_val);
  if (size == int64) scd(rcall, Address(addr, 0)); else sc(rcall, Address(addr, 0));
  beq(rcall, zr, retry);
  bind(done);
  sync();
  if (result_as_bool) {
    xorr(result, rscratch, expected);
    sltiu(result, result, 1);
  } else {
    mov(result, rscratch);
  }
}

void MacroAssembler::cmpxchgptr(Register oldv, Register newv, Register addr, Register tmp,
                                Label& succeed, Label* fail) {
  cmpxchg(addr, oldv, newv, int64, aq, rl, tmp);
  beq(tmp, oldv, succeed);
  mov(oldv, tmp);
  if (fail != nullptr) {
    b(*fail);
  }
}

void MacroAssembler::cmpxchg_obj_header(Register oldv, Register newv, Register obj, Register tmp,
                                        Label& succeed, Label* fail) {
  assert(oopDesc::mark_offset_in_bytes() == 0, "assumption");
  cmpxchgptr(oldv, newv, obj, tmp, succeed, fail);
}

// Only the linear scan: UseSecondarySupersTable is off on this port (vm_version_mips.cpp).
void MacroAssembler::check_klass_subtype_slow_path(Register sub_klass, Register super_klass,
                                                   Register tmp1_reg, Register tmp2_reg,
                                                   Label* L_success, Label* L_failure,
                                                   bool set_cond_codes) {
  check_klass_subtype_slow_path_linear(sub_klass, super_klass, tmp1_reg, tmp2_reg,
                                       L_success, L_failure, set_cond_codes);
}

// ---- ported from macroAssembler_riscv.cpp (subtype checks, lightweight locking) ----------

void MacroAssembler::check_klass_subtype(Register sub_klass,
                                         Register super_klass,
                                         Register tmp_reg,
                                         Label& L_success) {
  Label L_failure;
  check_klass_subtype_fast_path(sub_klass, super_klass, tmp_reg, &L_success, &L_failure, nullptr);
  check_klass_subtype_slow_path(sub_klass, super_klass, tmp_reg, noreg, &L_success, nullptr);
  bind(L_failure);
}

void MacroAssembler::check_klass_subtype_fast_path(Register sub_klass,
                                                   Register super_klass,
                                                   Register tmp_reg,
                                                   Label* L_success,
                                                   Label* L_failure,
                                                   Label* L_slow_path,
                                                   Register super_check_offset) {
  assert_different_registers(sub_klass, super_klass, tmp_reg, super_check_offset);
  bool must_load_sco = !super_check_offset->is_valid();
  if (must_load_sco) {
    assert(tmp_reg != noreg, "supply either a temp or a register offset");
  }

  Label L_fallthrough;
  int label_nulls = 0;
  if (L_success == nullptr)   { L_success   = &L_fallthrough; label_nulls++; }
  if (L_failure == nullptr)   { L_failure   = &L_fallthrough; label_nulls++; }
  if (L_slow_path == nullptr) { L_slow_path = &L_fallthrough; label_nulls++; }
  assert(label_nulls <= 1, "at most one null in batch");

  int sc_offset = in_bytes(Klass::secondary_super_cache_offset());
  int sco_offset = in_bytes(Klass::super_check_offset_offset());
  Address super_check_offset_addr(super_klass, sco_offset);

  // Hacked jmp, which may only be used just before L_fallthrough.
#define final_jmp(label)                                                \
  if (&(label) == &L_fallthrough) { /*do nothing*/ }                    \
  else                            j(label)             /*omit semi*/

  // If the pointers are equal, we are done (e.g., String[] elements).
  // This self-check enables sharing of secondary supertype arrays among
  // non-primary types such as array-of-interface. Otherwise, each such
  // type would need its own customized SSA.
  // We move this check to the front of the fast path because many
  // type checks are in fact trivially successful in this manner,
  // so we get a nicely predicted branch right at the start of the check.
  beq(sub_klass, super_klass, *L_success);

  // Check the supertype display:
  if (must_load_sco) {
    lwu(tmp_reg, super_check_offset_addr);
    super_check_offset = tmp_reg;
  }
  add(t0, sub_klass, super_check_offset);
  Address super_check_addr(t0);
  ld(t0, super_check_addr); // load displayed supertype
  beq(super_klass, t0, *L_success);

  // This check has worked decisively for primary supers.
  // Secondary supers are sought in the super_cache ('super_cache_addr').
  // (Secondary supers are interfaces and very deeply nested subtypes.)
  // This works in the same check above because of a tricky aliasing
  // between the super_Cache and the primary super display elements.
  // (The 'super_check_addr' can address either, as the case requires.)
  // Note that the cache is updated below if it does not help us find
  // what we need immediately.
  // So if it was a primary super, we can just fail immediately.
  // Otherwise, it's the slow path for us (no success at this point).

  mv(t1, sc_offset);
  if (L_failure == &L_fallthrough) {
    beq(super_check_offset, t1, *L_slow_path);
  } else {
    bne(super_check_offset, t1, *L_failure, /* is_far */ true);
    final_jmp(*L_slow_path);
  }

  bind(L_fallthrough);

#undef final_jmp
}

void MacroAssembler::repne_scan(Register addr, Register value, Register count,
                                Register tmp) {
  Label Lloop, Lexit;
  beqz(count, Lexit);
  bind(Lloop);
  ld(tmp, addr);
  beq(value, tmp, Lexit);
  addi(addr, addr, wordSize);
  subi(count, count, 1);
  bnez(count, Lloop);
  bind(Lexit);
}

void MacroAssembler::check_klass_subtype_slow_path_linear(Register sub_klass,
                                                          Register super_klass,
                                                          Register tmp1_reg,
                                                          Register tmp2_reg,
                                                          Label* L_success,
                                                          Label* L_failure,
                                                          bool set_cond_codes) {
  assert_different_registers(sub_klass, super_klass, tmp1_reg);
  if (tmp2_reg != noreg) {
    assert_different_registers(sub_klass, super_klass, tmp1_reg, tmp2_reg, t0);
  }
#define IS_A_TEMP(reg) ((reg) == tmp1_reg || (reg) == tmp2_reg)

  Label L_fallthrough;
  int label_nulls = 0;
  if (L_success == nullptr)   { L_success   = &L_fallthrough; label_nulls++; }
  if (L_failure == nullptr)   { L_failure   = &L_fallthrough; label_nulls++; }

  assert(label_nulls <= 1, "at most one null in the batch");

  // A couple of useful fields in sub_klass:
  int ss_offset = in_bytes(Klass::secondary_supers_offset());
  int sc_offset = in_bytes(Klass::secondary_super_cache_offset());
  Address secondary_supers_addr(sub_klass, ss_offset);
  Address super_cache_addr(     sub_klass, sc_offset);

  BLOCK_COMMENT("check_klass_subtype_slow_path");

  // Do a linear scan of the secondary super-klass chain.
  // This code is rarely used, so simplicity is a virtue here.
  // The repne_scan instruction uses fixed registers, which we must spill.
  // Don't worry too much about pre-existing connections with the input regs.

  assert(sub_klass != Rtos, "killed reg"); // killed by mv(Rtos, super)
  assert(sub_klass != a2, "killed reg"); // killed by la(a2, &pst_counter)

  RegSet pushed_registers;
  if (!IS_A_TEMP(a2)) {
    pushed_registers += a2;
  }
  if (!IS_A_TEMP(a5)) {
    pushed_registers += a5;
  }

  if (super_klass != Rtos) {
    if (!IS_A_TEMP(Rtos)) {
      pushed_registers += Rtos;
    }
  }

  push_reg(pushed_registers, sp);

  // Get super_klass value into Rtos (even if it was in a5 or a2)
  mv(Rtos, super_klass);

#ifndef PRODUCT
  incrementw(ExternalAddress((address)&SharedRuntime::_partial_subtype_ctr));
#endif // PRODUCT

  // We will consult the secondary-super array.
  ld(a5, secondary_supers_addr);
  // Load the array length.
  lwu(a2, Address(a5, Array<Klass*>::length_offset_in_bytes()));
  // Skip to start of data.
  addi(a5, a5, Array<Klass*>::base_offset_in_bytes());

  // Set t0 to an obvious invalid value, falling through by default
  mv(t0, -1);
  // Scan X12 words at [X15] for an occurrence of X10.
  repne_scan(a5, Rtos, a2, t0);

  // pop will restore Rtos, so we should use a temp register to keep its value
  mv(t1, Rtos);

  // Unspill the temp registers:
  pop_reg(pushed_registers, sp);

  bne(t1, t0, *L_failure);

  // Success. Cache the super we found an proceed in triumph.
  if (UseSecondarySupersCache) {
    sd(super_klass, super_cache_addr);
  }

  if (L_success != &L_fallthrough) {
    j(*L_success);
  }

#undef IS_A_TEMP

  bind(L_fallthrough);
}

void MacroAssembler::lightweight_lock(Register basic_lock, Register obj, Register tmp1, Register tmp2, Register tmp3, Label& slow) {
  assert(LockingMode == LM_LIGHTWEIGHT, "only used with new lightweight locking");
  assert_different_registers(basic_lock, obj, tmp1, tmp2, tmp3, t0);

  Label push;
  const Register top = tmp1;
  const Register mark = tmp2;
  const Register t = tmp3;

  // Preload the markWord. It is important that this is the first
  // instruction emitted as it is part of C1's null check semantics.
  ld(mark, Address(obj, oopDesc::mark_offset_in_bytes()));

  if (UseObjectMonitorTable) {
    // Clear cache in case fast locking succeeds or we need to take the slow-path.
    sd(zr, Address(basic_lock, BasicObjectLock::lock_offset() + in_ByteSize((BasicLock::object_monitor_cache_offset_in_bytes()))));
  }

  if (DiagnoseSyncOnValueBasedClasses != 0) {
    load_klass(tmp1, obj);
    lbu(tmp1, Address(tmp1, Klass::misc_flags_offset()));
    test_bit(tmp1, tmp1, exact_log2(KlassFlags::_misc_is_value_based_class));
    bnez(tmp1, slow, /* is_far */ true);
  }

  // Check if the lock-stack is full.
  lwu(top, Address(xthread, JavaThread::lock_stack_top_offset()));
  mv(t, (unsigned)LockStack::end_offset());
  bge(top, t, slow, /* is_far */ true);

  // Check for recursion.
  add(t, xthread, top);
  ld(t, Address(t, -oopSize));
  beq(obj, t, push);

  // Check header for monitor (0b10).
  test_bit(t, mark, exact_log2(markWord::monitor_value));
  bnez(t, slow, /* is_far */ true);

  // Try to lock. Transition lock-bits 0b01 => 0b00
  assert(oopDesc::mark_offset_in_bytes() == 0, "required to avoid a la");
  ori(mark, mark, markWord::unlocked_value);
  xori(t, mark, markWord::unlocked_value);
  cmpxchg(/*addr*/ obj, /*expected*/ mark, /*new*/ t, Assembler::int64,
          /*acquire*/ Assembler::aq, /*release*/ Assembler::relaxed, /*result*/ t);
  bne(mark, t, slow, /* is_far */ true);

  bind(push);
  // After successful lock, push object on lock-stack.
  add(t, xthread, top);
  sd(obj, Address(t));
  addiw(top, top, oopSize);
  sw(top, Address(xthread, JavaThread::lock_stack_top_offset()));
}

// Implements ligthweight-unlocking.
//
// - obj: the object to be unlocked
// - tmp1, tmp2, tmp3: temporary registers
// - slow: branched to if unlocking fails
void MacroAssembler::lightweight_unlock(Register obj, Register tmp1, Register tmp2, Register tmp3, Label& slow) {
  assert(LockingMode == LM_LIGHTWEIGHT, "only used with new lightweight locking");
  assert_different_registers(obj, tmp1, tmp2, tmp3, t0);

#ifdef ASSERT
  {
    // Check for lock-stack underflow.
    Label stack_ok;
    lwu(tmp1, Address(xthread, JavaThread::lock_stack_top_offset()));
    mv(tmp2, (unsigned)LockStack::start_offset());
    bge(tmp1, tmp2, stack_ok);
    STOP("Lock-stack underflow");
    bind(stack_ok);
  }
#endif

  Label unlocked, push_and_slow;
  const Register top = tmp1;
  const Register mark = tmp2;
  const Register t = tmp3;

  // Check if obj is top of lock-stack.
  lwu(top, Address(xthread, JavaThread::lock_stack_top_offset()));
  subiw(top, top, oopSize);
  add(t, xthread, top);
  ld(t, Address(t));
  bne(obj, t, slow, /* is_far */ true);

  // Pop lock-stack.
  DEBUG_ONLY(add(t, xthread, top);)
  DEBUG_ONLY(sd(zr, Address(t));)
  sw(top, Address(xthread, JavaThread::lock_stack_top_offset()));

  // Check if recursive.
  add(t, xthread, top);
  ld(t, Address(t, -oopSize));
  beq(obj, t, unlocked);

  // Not recursive. Check header for monitor (0b10).
  ld(mark, Address(obj, oopDesc::mark_offset_in_bytes()));
  test_bit(t, mark, exact_log2(markWord::monitor_value));
  bnez(t, push_and_slow);

#ifdef ASSERT
  // Check header not unlocked (0b01).
  Label not_unlocked;
  test_bit(t, mark, exact_log2(markWord::unlocked_value));
  beqz(t, not_unlocked);
  stop("lightweight_unlock already unlocked");
  bind(not_unlocked);
#endif

  // Try to unlock. Transition lock bits 0b00 => 0b01
  assert(oopDesc::mark_offset_in_bytes() == 0, "required to avoid lea");
  ori(t, mark, markWord::unlocked_value);
  cmpxchg(/*addr*/ obj, /*expected*/ mark, /*new*/ t, Assembler::int64,
          /*acquire*/ Assembler::relaxed, /*release*/ Assembler::rl, /*result*/ t);
  beq(mark, t, unlocked);

  bind(push_and_slow);
  // Restore lock-stack and handle the unlock in runtime.
  DEBUG_ONLY(add(t, xthread, top);)
  DEBUG_ONLY(sd(obj, Address(t));)
  addiw(top, top, oopSize);
  sw(top, Address(xthread, JavaThread::lock_stack_top_offset()));
  j(slow);

  bind(unlocked);
}


void MacroAssembler::incrementw(const Address dst, int32_t value, Register tmp1, Register tmp2) {
  lw(tmp1, dst);
  addiw(tmp1, tmp1, value);
  sw(tmp1, dst);
}

static const RegSet call_clobbered_gprs =
  RegSet::of(v0, v1) + RegSet::range(a0, a7) + RegSet::range(t0, t3) + RegSet::of(t8, t9);
static const int n_call_clobbered_fprs = 24;   // f0-f23

void MacroAssembler::push_call_clobbered_registers_except(RegSet exclude) {
  push_reg(call_clobbered_gprs - exclude, sp);
  add_imm(sp, sp, -n_call_clobbered_fprs * wordSize);
  for (int i = 0; i < n_call_clobbered_fprs; i++) {
    sdc1(as_FloatRegister(i), Address(sp, i * wordSize));
  }
}

void MacroAssembler::pop_call_clobbered_registers_except(RegSet exclude) {
  for (int i = 0; i < n_call_clobbered_fprs; i++) {
    ldc1(as_FloatRegister(i), Address(sp, i * wordSize));
  }
  add_imm(sp, sp, n_call_clobbered_fprs * wordSize);
  pop_reg(call_clobbered_gprs - exclude, sp);
}

static void atomic_add_impl(MacroAssembler* masm, bool wide, Register prev, RegisterOrConstant incr, Register addr) {
  assert_different_registers(addr, rscratch, rcall);
  if (incr.is_register()) {
    assert_different_registers(incr.as_register(), rscratch, rcall);
  }
  Label retry;
  masm->sync();
  masm->bind(retry);
  if (wide) masm->lld(rscratch, Address(addr, 0)); else masm->ll(rscratch, Address(addr, 0));
  if (incr.is_register()) {
    if (wide) masm->daddu(rcall, rscratch, incr.as_register()); else masm->addu(rcall, rscratch, incr.as_register());
  } else {
    assert(Assembler::is_simm16(incr.as_constant()), "small increments only");
    if (wide) masm->daddiu(rcall, rscratch, incr.as_constant()); else masm->addiu(rcall, rscratch, incr.as_constant());
  }
  if (wide) masm->scd(rcall, Address(addr, 0)); else masm->sc(rcall, Address(addr, 0));
  masm->beq(rcall, zr, retry);
  masm->sync();
  if (prev->is_valid()) {
    masm->mov(prev, rscratch);
  }
}

void MacroAssembler::atomic_add(Register prev, RegisterOrConstant incr, Register addr) {
  atomic_add_impl(this, true, prev, incr, addr);
}

void MacroAssembler::atomic_addw(Register prev, RegisterOrConstant incr, Register addr) {
  atomic_add_impl(this, false, prev, incr, addr);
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
