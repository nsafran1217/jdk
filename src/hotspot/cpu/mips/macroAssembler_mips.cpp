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
#include "gc/shared/barrierSet.hpp"
#include "gc/shared/barrierSetAssembler.hpp"
#include "gc/shared/cardTable.hpp"
#include "compiler/oopMap.hpp"
#include "code/compiledIC.hpp"
#include "runtime/jniHandles.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "memory/universe.hpp"
#include "gc/shared/cardTableBarrierSet.hpp"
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

// Metadata and oop immediates: an li48 with a relocation (filled in when the code is
// installed, patched when the value changes). A null placeholder gets its own index.
void MacroAssembler::mov_metadata(Register dst, Metadata* obj) {
  int index = (obj == nullptr) ? oop_recorder()->allocate_metadata_index(obj)
                               : oop_recorder()->find_index(obj);
  relocate(metadata_Relocation::spec(index));
  li48(dst, (int64_t)(uintptr_t)obj);
}

void MacroAssembler::movoop(Register dst, jobject obj) {
  int index;
  if (obj == nullptr) {
    index = oop_recorder()->allocate_oop_index(obj);
  } else {
#ifdef ASSERT
    {
      ThreadInVMfromUnknown tiv;
      assert(Universe::heap()->is_in(JNIHandles::resolve(obj)), "should be real oop");
    }
#endif
    index = oop_recorder()->find_index(obj);
  }
  relocate(oop_Relocation::spec(index));
  li48(dst, (int64_t)(uintptr_t)obj);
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
    if (code()->contains(last_java_pc)) {
      // a pc in this code: relocated with it (see la(Register, Label&))
      relocate(internal_word_Relocation::spec_for_immediate());
    }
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
  // The label's address, relocated with the code (la).
  la(tmp, L);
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

// From macroAssembler_riscv.cpp.

void MacroAssembler::access_load_at(BasicType type, DecoratorSet decorators,
                                    Register dst, Address src,
                                    Register tmp1, Register tmp2) {
  BarrierSetAssembler *bs = BarrierSet::barrier_set()->barrier_set_assembler();
  decorators = AccessInternal::decorator_fixup(decorators, type);
  bool as_raw = (decorators & AS_RAW) != 0;
  if (as_raw) {
    bs->BarrierSetAssembler::load_at(this, decorators, type, dst, src, tmp1, tmp2);
  } else {
    bs->load_at(this, decorators, type, dst, src, tmp1, tmp2);
  }
}

void MacroAssembler::access_store_at(BasicType type, DecoratorSet decorators,
                                     Address dst, Register val,
                                     Register tmp1, Register tmp2, Register tmp3) {
  BarrierSetAssembler *bs = BarrierSet::barrier_set()->barrier_set_assembler();
  decorators = AccessInternal::decorator_fixup(decorators, type);
  bool as_raw = (decorators & AS_RAW) != 0;
  if (as_raw) {
    bs->BarrierSetAssembler::store_at(this, decorators, type, dst, val, tmp1, tmp2, tmp3);
  } else {
    bs->store_at(this, decorators, type, dst, val, tmp1, tmp2, tmp3);
  }
}

void MacroAssembler::load_heap_oop(Register dst, Address src, Register tmp1,
                                   Register tmp2, DecoratorSet decorators) {
  access_load_at(T_OBJECT, IN_HEAP | decorators, dst, src, tmp1, tmp2);
}

void MacroAssembler::load_heap_oop_not_null(Register dst, Address src, Register tmp1,
                                            Register tmp2, DecoratorSet decorators) {
  access_load_at(T_OBJECT, IN_HEAP | IS_NOT_NULL, dst, src, tmp1, tmp2);
}

void MacroAssembler::store_heap_oop(Address dst, Register val, Register tmp1,
                                    Register tmp2, Register tmp3, DecoratorSet decorators) {
  access_store_at(T_OBJECT, IN_HEAP | decorators, dst, val, tmp1, tmp2, tmp3);
}

void MacroAssembler::resolve_oop_handle(Register result, Register tmp1, Register tmp2) {
  // OopHandle::resolve is an indirection.
  assert_different_registers(result, tmp1, tmp2);
  access_load_at(T_OBJECT, IN_NATIVE, result, Address(result, 0), tmp1, tmp2);
}

void MacroAssembler::resolve_weak_handle(Register result, Register tmp1, Register tmp2) {
  assert_different_registers(result, tmp1, tmp2);
  Label resolved;

  // A null weak handle resolves to null.
  beqz(result, resolved);

  // Only 64 bit platforms support GCs that require a tmp register
  // Only IN_HEAP loads require a thread_tmp register
  // WeakHandle::resolve is an indirection like jweak.
  access_load_at(T_OBJECT, IN_NATIVE | ON_PHANTOM_OOP_REF,
                 result, Address(result), tmp1, tmp2);
  bind(resolved);
}

void MacroAssembler::resolve_jobject(Register value, Register tmp1, Register tmp2) {
  assert_different_registers(value, tmp1, tmp2);
  Label done, tagged, weak_tagged;

  beqz(value, done);           // Use null as-is.
  // Test for tag.
  andi(tmp1, value, JNIHandles::tag_mask);
  bnez(tmp1, tagged);

  // Resolve local handle
  access_load_at(T_OBJECT, IN_NATIVE | AS_RAW, value, Address(value, 0), tmp1, tmp2);
  verify_oop(value);
  j(done);

  bind(tagged);
  // Test for jweak tag.
  STATIC_ASSERT(JNIHandles::TypeTag::weak_global == 0b1);
  test_bit(tmp1, value, exact_log2(JNIHandles::TypeTag::weak_global));
  bnez(tmp1, weak_tagged);

  // Resolve global handle
  access_load_at(T_OBJECT, IN_NATIVE, value,
                 Address(value, -JNIHandles::TypeTag::global), tmp1, tmp2);
  verify_oop(value);
  j(done);

  bind(weak_tagged);
  // Resolve jweak.
  access_load_at(T_OBJECT, IN_NATIVE | ON_PHANTOM_OOP_REF, value,
                 Address(value, -JNIHandles::TypeTag::weak_global), tmp1, tmp2);
  verify_oop(value);

  bind(done);
}

void MacroAssembler::load_method_holder_cld(Register result, Register method) {
  load_method_holder(result, method);
  ld(result, Address(result, InstanceKlass::class_loader_data_offset()));
}

void MacroAssembler::load_method_holder(Register holder, Register method) {
  ld(holder, Address(method, Method::const_offset()));                      // ConstMethod*
  ld(holder, Address(holder, ConstMethod::constants_offset()));             // ConstantPool*
  ld(holder, Address(holder, ConstantPool::pool_holder_offset()));          // InstanceKlass*
}

void MacroAssembler::load_mirror(Register dst, Register method, Register tmp1, Register tmp2) {
  const int mirror_offset = in_bytes(Klass::java_mirror_offset());
  ld(dst, Address(xmethod, Method::const_offset()));
  ld(dst, Address(dst, ConstMethod::constants_offset()));
  ld(dst, Address(dst, ConstantPool::pool_holder_offset()));
  ld(dst, Address(dst, mirror_offset));
  resolve_oop_handle(dst, tmp1, tmp2);
}

void MacroAssembler::load_narrow_klass_compact(Register dst, Register src) {
  assert(UseCompactObjectHeaders, "expects UseCompactObjectHeaders");
  ld(dst, Address(src, oopDesc::mark_offset_in_bytes()));
  srli(dst, dst, markWord::klass_shift);
}

void MacroAssembler::load_klass(Register dst, Register src, Register tmp) {
  assert_different_registers(dst, tmp);
  assert_different_registers(src, tmp);
  if (UseCompactObjectHeaders) {
    load_narrow_klass_compact(dst, src);
    decode_klass_not_null(dst, tmp);
  } else if (UseCompressedClassPointers) {
    lwu(dst, Address(src, oopDesc::klass_offset_in_bytes()));
    decode_klass_not_null(dst, tmp);
  } else {
    ld(dst, Address(src, oopDesc::klass_offset_in_bytes()));
  }
}

void MacroAssembler::store_klass(Register dst, Register src, Register tmp) {
  // FIXME: Should this be a store release? concurrent gcs assumes
  // klass length is valid if klass field is not null.
  assert(!UseCompactObjectHeaders, "not with compact headers");
  if (UseCompressedClassPointers) {
    encode_klass_not_null(src, tmp);
    sw(src, Address(dst, oopDesc::klass_offset_in_bytes()));
  } else {
    sd(src, Address(dst, oopDesc::klass_offset_in_bytes()));
  }
}

void MacroAssembler::store_klass_gap(Register dst, Register src) {
  assert(!UseCompactObjectHeaders, "not with compact headers");
  if (UseCompressedClassPointers) {
    // Store to klass gap in destination
    sw(src, Address(dst, oopDesc::klass_gap_offset_in_bytes()));
  }
}

void MacroAssembler::cmp_klass_compressed(Register oop, Register trial_klass, Register tmp, Label &L, bool equal) {
  if (UseCompactObjectHeaders) {
    load_narrow_klass_compact(tmp, oop);
  } else if (UseCompressedClassPointers) {
    lwu(tmp, Address(oop, oopDesc::klass_offset_in_bytes()));
  } else {
    ld(tmp, Address(oop, oopDesc::klass_offset_in_bytes()));
  }
  if (equal) {
    beq(trial_klass, tmp, L);
  } else {
    bne(trial_klass, tmp, L);
  }
}

void MacroAssembler::decode_klass_not_null(Register r, Register tmp) {
  assert_different_registers(r, tmp);
  decode_klass_not_null(r, r, tmp);
}

void MacroAssembler::decode_klass_not_null(Register dst, Register src, Register tmp) {
  assert(UseCompressedClassPointers, "should only be used for compressed headers");

  if (CompressedKlassPointers::base() == nullptr) {
    if (CompressedKlassPointers::shift() != 0) {
      slli(dst, src, CompressedKlassPointers::shift());
    } else {
      mv(dst, src);
    }
    return;
  }

  Register xbase = dst;
  if (dst == src) {
    xbase = tmp;
  }

  assert_different_registers(src, xbase);
  mv(xbase, (uintptr_t)CompressedKlassPointers::base());

  if (CompressedKlassPointers::shift() != 0) {
    Register t = src == dst ? dst : t0;
    assert_different_registers(t, xbase);
    shadd(dst, src, xbase, t, CompressedKlassPointers::shift());
  } else {
    add(dst, xbase, src);
  }
}

void MacroAssembler::encode_klass_not_null(Register r, Register tmp) {
  assert_different_registers(r, tmp);
  encode_klass_not_null(r, r, tmp);
}

void MacroAssembler::encode_klass_not_null(Register dst, Register src, Register tmp) {
  assert(UseCompressedClassPointers, "should only be used for compressed headers");

  if (CompressedKlassPointers::base() == nullptr) {
    if (CompressedKlassPointers::shift() != 0) {
      srli(dst, src, CompressedKlassPointers::shift());
    } else {
      mv(dst, src);
    }
    return;
  }

  if (((uint64_t)CompressedKlassPointers::base() & 0xffffffff) == 0 &&
      CompressedKlassPointers::shift() == 0) {
    zext(dst, src, 32);
    return;
  }

  Register xbase = dst;
  if (dst == src) {
    xbase = tmp;
  }

  assert_different_registers(src, xbase);
  mv(xbase, (uintptr_t)CompressedKlassPointers::base());
  sub(dst, src, xbase);
  if (CompressedKlassPointers::shift() != 0) {
    srli(dst, dst, CompressedKlassPointers::shift());
  }
}

void MacroAssembler::encode_heap_oop(Register d, Register s) {
  verify_oop_msg(s, "broken oop in encode_heap_oop");
  if (CompressedOops::base() == nullptr) {
    if (CompressedOops::shift() != 0) {
      assert (LogMinObjAlignmentInBytes == CompressedOops::shift(), "decode alg wrong");
      srli(d, s, LogMinObjAlignmentInBytes);
    } else {
      mv(d, s);
    }
  } else {
    Label notNull;
    sub(d, s, xheapbase);
    bgez(d, notNull);
    mv(d, zr);
    bind(notNull);
    if (CompressedOops::shift() != 0) {
      assert (LogMinObjAlignmentInBytes == CompressedOops::shift(), "decode alg wrong");
      srli(d, d, CompressedOops::shift());
    }
  }
}

void MacroAssembler::encode_heap_oop_not_null(Register r) {
#ifdef ASSERT
  if (CheckCompressedOops) {
    Label ok;
    bnez(r, ok);
    stop("null oop passed to encode_heap_oop_not_null");
    bind(ok);
  }
#endif
  verify_oop_msg(r, "broken oop in encode_heap_oop_not_null");
  if (CompressedOops::base() != nullptr) {
    sub(r, r, xheapbase);
  }
  if (CompressedOops::shift() != 0) {
    assert(LogMinObjAlignmentInBytes == CompressedOops::shift(), "decode alg wrong");
    srli(r, r, LogMinObjAlignmentInBytes);
  }
}

void MacroAssembler::encode_heap_oop_not_null(Register dst, Register src) {
#ifdef ASSERT
  if (CheckCompressedOops) {
    Label ok;
    bnez(src, ok);
    stop("null oop passed to encode_heap_oop_not_null2");
    bind(ok);
  }
#endif
  verify_oop_msg(src, "broken oop in encode_heap_oop_not_null2");

  Register data = src;
  if (CompressedOops::base() != nullptr) {
    sub(dst, src, xheapbase);
    data = dst;
  }
  if (CompressedOops::shift() != 0) {
    assert(LogMinObjAlignmentInBytes == CompressedOops::shift(), "decode alg wrong");
    srli(dst, data, LogMinObjAlignmentInBytes);
    data = dst;
  }
  if (data == src) {
    mv(dst, src);
  }
}

void MacroAssembler::decode_heap_oop(Register d, Register s) {
  if (CompressedOops::base() == nullptr) {
    if (CompressedOops::shift() != 0 || d != s) {
      slli(d, s, CompressedOops::shift());
    }
  } else {
    Label done;
    mv(d, s);
    beqz(s, done);
    shadd(d, s, xheapbase, d, LogMinObjAlignmentInBytes);
    bind(done);
  }
  verify_oop_msg(d, "broken oop in decode_heap_oop");
}

void MacroAssembler::decode_heap_oop_not_null(Register r) {
  decode_heap_oop_not_null(r, r);
}

void MacroAssembler::decode_heap_oop_not_null(Register dst, Register src) {
  assert(UseCompressedOops, "should only be used for compressed headers");
  assert(Universe::heap() != nullptr, "java heap should be initialized");
  // Cannot assert, unverified entry point counts instructions (see .ad file)
  // vtableStubs also counts instructions in pd_code_size_limit.
  // Also do not verify_oop as this is called by verify_oop.
  if (CompressedOops::shift() != 0) {
    assert(LogMinObjAlignmentInBytes == CompressedOops::shift(), "decode alg wrong");
    slli(dst, src, LogMinObjAlignmentInBytes);
    if (CompressedOops::base() != nullptr) {
      add(dst, xheapbase, dst);
    }
  } else {
    assert(CompressedOops::base() == nullptr, "sanity");
    mv(dst, src);
  }
}

// ---- riscv's helper vocabulary (macroAssembler_mips.hpp) ----------------------------------

void MacroAssembler::la(Register rd, const Address& adr) {
  lea(rd, adr);
}

// A label's address is absolute here (riscv's is pc-relative), so it carries an internal-word
// relocation: when the code is copied out of its CodeBuffer the li48 is moved along with it.
void MacroAssembler::la(Register rd, Label& L) {
  relocate(internal_word_Relocation::spec_for_immediate());
  if (L.is_bound()) {
    li48(rd, (int64_t)(uintptr_t)code()->locator_address(L.loc()));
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

int MacroAssembler::push_fp(FloatRegSet regset, Register stack) {
  int count = regset.size();
  if (count == 0) {
    return 0;
  }
  int offset = is_even(count) ? 0 : wordSize;
  add_imm(stack, stack, -(count * wordSize + offset));
  int i = 0;
  for (RegSetIterator<FloatRegister> it = regset.begin(); *it != fnoreg; ++it, ++i) {
    sdc1(*it, Address(stack, offset + i * wordSize));
  }
  return count;
}

int MacroAssembler::pop_fp(FloatRegSet regset, Register stack) {
  int count = regset.size();
  if (count == 0) {
    return 0;
  }
  int offset = is_even(count) ? 0 : wordSize;
  int i = 0;
  for (RegSetIterator<FloatRegister> it = regset.begin(); *it != fnoreg; ++it, ++i) {
    ldc1(*it, Address(stack, offset + i * wordSize));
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

// dst may be any of the others (lcmp calls cmp_l2i(t0, a, b) with tmp = t0), so the
// intermediate goes through $at.
void MacroAssembler::cmp_l2i(Register dst, Register src1, Register src2, Register tmp) {
  assert_different_registers(rscratch, src1, src2);
  slt(rscratch, src1, src2);
  slt(dst, src2, src1);
  dsubu(dst, dst, rscratch);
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
    bgtu(in_nmethod ? sp : fp, tmp_reg, slow_path, /* is_far */ true);   // C2: a stub at the end
  } else {
    test_bit(tmp_reg, tmp_reg, exact_log2(SafepointMechanism::poll_bit()));
    bnez(tmp_reg, slow_path, /* is_far */ true);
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
  // int32 compares sign-extended values, uint32 (narrow oops) zero-extended ones.
  assert(size == int64 || size == int32 || size == uint32, "only 32- and 64-bit cmpxchg");
  assert_different_registers(addr, expected, rscratch, rcall);
  assert_different_registers(new_val, rscratch, rcall);
  Label retry, done;
  sync();
  bind(retry);
  if (size == int64) lld(rscratch, Address(addr, 0)); else ll(rscratch, Address(addr, 0));
  if (size == uint32) zext(rscratch, rscratch, 32);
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

// As riscv's set, by role: not t0/t1, the MacroAssembler temps (riscv x5/x6), which riscv-derived
// callers keep results in across a pop (the nmethod entry barrier stub's "deoptimize?" flag).
static const RegSet call_clobbered_gprs =
  RegSet::of(v0, v1) + RegSet::range(a0, a7) + RegSet::of(t2, t3) + RegSet::of(t8, t9);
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

// ---- ported from macroAssembler_riscv.cpp (class init barrier, itable/vtable lookup, TLAB) --

void MacroAssembler::clinit_barrier(Register klass, Register tmp, Label* L_fast_path, Label* L_slow_path) {
  assert(L_fast_path != nullptr || L_slow_path != nullptr, "at least one is required");
  assert_different_registers(klass, xthread, tmp);

  Label L_fallthrough, L_tmp;
  if (L_fast_path == nullptr) {
    L_fast_path = &L_fallthrough;
  } else if (L_slow_path == nullptr) {
    L_slow_path = &L_fallthrough;
  }

  // Fast path check: class is fully initialized
  lbu(tmp, Address(klass, InstanceKlass::init_state_offset()));
  membar(MacroAssembler::LoadLoad | MacroAssembler::LoadStore);
  sub(tmp, tmp, InstanceKlass::fully_initialized);
  beqz(tmp, *L_fast_path);

  // Fast path check: current thread is initializer thread
  ld(tmp, Address(klass, InstanceKlass::init_thread_offset()));

  if (L_slow_path == &L_fallthrough) {
    beq(xthread, tmp, *L_fast_path);
    bind(*L_slow_path);
  } else if (L_fast_path == &L_fallthrough) {
    bne(xthread, tmp, *L_slow_path);
    bind(*L_fast_path);
  } else {
    Unimplemented();
  }
}

void MacroAssembler::lookup_interface_method(Register recv_klass,
                                             Register intf_klass,
                                             RegisterOrConstant itable_index,
                                             Register method_result,
                                             Register scan_tmp,
                                             Label& L_no_such_interface,
                                             bool return_method) {
  assert_different_registers(recv_klass, intf_klass, scan_tmp);
  assert_different_registers(method_result, intf_klass, scan_tmp);
  assert(recv_klass != method_result || !return_method,
         "recv_klass can be destroyed when method isn't needed");
  assert(itable_index.is_constant() || itable_index.as_register() == method_result,
         "caller must use same register for non-constant itable index as for method");

  // Compute start of first itableOffsetEntry (which is at the end of the vtable).
  int vtable_base = in_bytes(Klass::vtable_start_offset());
  int itentry_off = in_bytes(itableMethodEntry::method_offset());
  int scan_step   = itableOffsetEntry::size() * wordSize;
  int vte_size    = vtableEntry::size_in_bytes();
  assert(vte_size == wordSize, "else adjust times_vte_scale");

  lwu(scan_tmp, Address(recv_klass, Klass::vtable_length_offset()));

  // Could store the aligned, prescaled offset in the klass.
  shadd(scan_tmp, scan_tmp, recv_klass, scan_tmp, 3);
  add(scan_tmp, scan_tmp, vtable_base);

  if (return_method) {
    // Adjust recv_klass by scaled itable_index, so we can free itable_index.
    assert(itableMethodEntry::size() * wordSize == wordSize, "adjust the scaling in the code below");
    if (itable_index.is_register()) {
      slli(t0, itable_index.as_register(), 3);
    } else {
      mv(t0, itable_index.as_constant() << 3);
    }
    add(recv_klass, recv_klass, t0);
    if (itentry_off) {
      add(recv_klass, recv_klass, itentry_off);
    }
  }

  Label search, found_method;

  ld(method_result, Address(scan_tmp, itableOffsetEntry::interface_offset()));
  beq(intf_klass, method_result, found_method);
  bind(search);
  // Check that the previous entry is non-null. A null entry means that
  // the receiver class doesn't implement the interface, and wasn't the
  // same as when the caller was compiled.
  beqz(method_result, L_no_such_interface, /* is_far */ true);
  addi(scan_tmp, scan_tmp, scan_step);
  ld(method_result, Address(scan_tmp, itableOffsetEntry::interface_offset()));
  bne(intf_klass, method_result, search);

  bind(found_method);

  // Got a hit.
  if (return_method) {
    lwu(scan_tmp, Address(scan_tmp, itableOffsetEntry::offset_offset()));
    add(method_result, recv_klass, scan_tmp);
    ld(method_result, Address(method_result));
  }
}

void MacroAssembler::lookup_virtual_method(Register recv_klass,
                                           RegisterOrConstant vtable_index,
                                           Register method_result) {
  const ByteSize base = Klass::vtable_start_offset();
  assert(vtableEntry::size() * wordSize == 8,
         "adjust the scaling in the code below");
  int vtable_offset_in_bytes = in_bytes(base + vtableEntry::method_offset());

  if (vtable_index.is_register()) {
    shadd(method_result, vtable_index.as_register(), recv_klass, method_result, LogBytesPerWord);
    ld(method_result, Address(method_result, vtable_offset_in_bytes));
  } else {
    vtable_offset_in_bytes += vtable_index.as_constant() * wordSize;
    ld(method_result, form_address(method_result, recv_klass, vtable_offset_in_bytes));
  }
}

void MacroAssembler::tlab_allocate(Register obj,
                                   Register var_size_in_bytes,
                                   int con_size_in_bytes,
                                   Register tmp1,
                                   Register tmp2,
                                   Label& slow_case,
                                   bool is_far) {
  BarrierSetAssembler *bs = BarrierSet::barrier_set()->barrier_set_assembler();
  bs->tlab_allocate(this, obj, var_size_in_bytes, con_size_in_bytes, tmp1, tmp2, slow_case);
}


void MacroAssembler::load_byte_map_base(Register reg) {
  CardTable::CardValue* byte_map_base =
    ((CardTableBarrierSet*)(BarrierSet::barrier_set()))->card_table()->byte_map_base();
  li(reg, (int64_t)(uintptr_t)byte_map_base);
}

// ---- inline cache check, stack banging, calls ------------------------------------------

// Two loads, beq + its delay slot, then far_jump (li48 $at; jr; nop).
int MacroAssembler::ic_check_size() {
  return MacroAssembler::instruction_size * (2 + 2 + 6 + (UseCompactObjectHeaders ? 1 : 0));
}

int MacroAssembler::ic_check(int end_alignment) {
  Register receiver = j_rarg0;
  Register data = t0;
  Register tmp1 = t1;
  Register tmp2 = t2;

  align(end_alignment, ic_check_size());
  int uep_offset = offset();

  // CompiledICData::_speculated_klass is a uintptr_t holding the narrow klass zero-extended
  // when class pointers are compressed. Load all 64 bits: riscv's lwu reads its low half there
  // (little-endian), here it would read the high half (0), and every call through a
  // monomorphic inline cache missed and went to the runtime (~80us each on biggreen).
  if (UseCompactObjectHeaders) {
    load_narrow_klass_compact(tmp1, receiver);
    ld(tmp2, Address(data, CompiledICData::speculated_klass_offset()));
  } else if (UseCompressedClassPointers) {
    lwu(tmp1, Address(receiver, oopDesc::klass_offset_in_bytes()));
    ld(tmp2, Address(data, CompiledICData::speculated_klass_offset()));
  } else {
    ld(tmp1, Address(receiver, oopDesc::klass_offset_in_bytes()));
    ld(tmp2, Address(data, CompiledICData::speculated_klass_offset()));
  }

  Label ic_hit;
  beq(tmp1, tmp2, ic_hit);
  far_jump(SharedRuntime::get_ic_miss_stub());
  bind(ic_hit);

  assert(offset() - uep_offset == ic_check_size(), "ic_check_size is wrong");
  assert((offset() % end_alignment) == 0, "Misaligned verified entry point.");
  return uep_offset;
}

void MacroAssembler::bang_stack_size(Register size, Register tmp) {
  assert_different_registers(tmp, size, t0);
  mv(t0, (int)os::vm_page_size());
  Label loop;
  bind(loop);
  sub(tmp, sp, t0);
  subw(size, size, t0);
  sd(size, Address(tmp));
  bgtz(size, loop);

  for (int i = 0; i < (int)(StackOverflow::stack_shadow_zone_size() / (int)os::vm_page_size()) - 1; i++) {
    sub(tmp, tmp, (int)os::vm_page_size());
    sd(size, Address(tmp, 0));
  }
}

address MacroAssembler::patchable_call(address target, const RelocationHolder& rspec) {
  if (!is_aligned(offset(), BytesPerLong)) {
    nop();
  }
  address call_pc = pc();
  if (rspec.type() != relocInfo::none) {
    relocate(rspec);
  }
  emit_int32(mips::Bgezal(0, 3));                    // bal 1f: ra = the target word
  emit_int32(mips::Nop());
  emit_int32((uint32_t)((uint64_t)(uintptr_t)target >> 32));
  emit_int32((uint32_t)(uintptr_t)target);
  Assembler::ld(rcall, Address(ra, 0));              // 1:
  jalr(rcall);                                       // jalr $t9; nop
  assert(pc() - call_pc == NativeCall::instruction_size, "NativeCall shape");
  return call_pc;
}

void MacroAssembler::post_call_nop() {
  if (!Continuations::enabled()) {
    return;
  }
  Unimplemented();
}

// ---- native wrapper argument moves (riscv's, with N64's register-to-stack cases) -----

// A stack slot of the caller (incoming, fp-relative) or of this frame's outgoing area.
static int reg2offset_in(VMReg r) {
  return r->reg2stack() * VMRegImpl::stack_slot_size;
}
static int reg2offset_out(VMReg r) {
  return (r->reg2stack() + SharedRuntime::out_preserve_stack_slots()) * VMRegImpl::stack_slot_size;
}

// An int: in a Java stack slot it is bytes 0-3 (lw reads it); in a C stack slot it is the
// whole slot, sign-extended (N64).
void MacroAssembler::move32_64(VMRegPair src, VMRegPair dst, Register tmp) {
  if (src.first()->is_stack()) {
    if (dst.first()->is_stack()) {
      lw(tmp, Address(fp, reg2offset_in(src.first())));
      sd(tmp, Address(sp, reg2offset_out(dst.first())));
    } else {
      lw(dst.first()->as_Register(), Address(fp, reg2offset_in(src.first())));
    }
  } else if (dst.first()->is_stack()) {
    sext(tmp, src.first()->as_Register(), 32);
    sd(tmp, Address(sp, reg2offset_out(dst.first())));
  } else {
    sext(dst.first()->as_Register(), src.first()->as_Register(), 32);
  }
}

// A float: bytes 0-3 of a stack slot on both sides (GCC pads N64 stack floats upward).
void MacroAssembler::float_move(VMRegPair src, VMRegPair dst, Register tmp) {
  if (src.first()->is_stack()) {
    if (dst.first()->is_stack()) {
      lw(tmp, Address(fp, reg2offset_in(src.first())));
      sw(tmp, Address(sp, reg2offset_out(dst.first())));
    } else {
      flw(dst.first()->as_FloatRegister(), Address(fp, reg2offset_in(src.first())));
    }
  } else if (dst.first()->is_stack()) {
    fsw(src.first()->as_FloatRegister(), Address(sp, reg2offset_out(dst.first())));
  } else if (src.first() != dst.first()) {
    fmv_s(dst.first()->as_FloatRegister(), src.first()->as_FloatRegister());
  }
}

void MacroAssembler::long_move(VMRegPair src, VMRegPair dst, Register tmp) {
  if (src.first()->is_stack()) {
    if (dst.first()->is_stack()) {
      ld(tmp, Address(fp, reg2offset_in(src.first())));
      sd(tmp, Address(sp, reg2offset_out(dst.first())));
    } else {
      ld(dst.first()->as_Register(), Address(fp, reg2offset_in(src.first())));
    }
  } else if (dst.first()->is_stack()) {
    sd(src.first()->as_Register(), Address(sp, reg2offset_out(dst.first())));
  } else if (dst.first() != src.first()) {
    mv(dst.first()->as_Register(), src.first()->as_Register());
  }
}

void MacroAssembler::double_move(VMRegPair src, VMRegPair dst, Register tmp) {
  if (src.first()->is_stack()) {
    if (dst.first()->is_stack()) {
      ld(tmp, Address(fp, reg2offset_in(src.first())));
      sd(tmp, Address(sp, reg2offset_out(dst.first())));
    } else {
      fld(dst.first()->as_FloatRegister(), Address(fp, reg2offset_in(src.first())));
    }
  } else if (dst.first()->is_stack()) {
    fsd(src.first()->as_FloatRegister(), Address(sp, reg2offset_out(dst.first())));
  } else if (src.first() != dst.first()) {
    fmv_d(dst.first()->as_FloatRegister(), src.first()->as_FloatRegister());
  }
}

// An oop argument becomes a handle: the address of a stack slot holding it, or null.
void MacroAssembler::object_move(OopMap* map, int oop_handle_offset, int framesize_in_slots,
                                 VMRegPair src, VMRegPair dst, bool is_receiver, int* receiver_offset) {
  assert_cond(map != nullptr && receiver_offset != nullptr);
  Register rHandle = dst.first()->is_stack() ? t1 : dst.first()->as_Register();

  if (src.first()->is_stack()) {
    // Oop is already on the stack as an argument
    int offset_in_older_frame = src.first()->reg2stack() + SharedRuntime::out_preserve_stack_slots();
    map->set_oop(VMRegImpl::stack2reg(offset_in_older_frame + framesize_in_slots));
    if (is_receiver) {
      *receiver_offset = (offset_in_older_frame + framesize_in_slots) * VMRegImpl::stack_slot_size;
    }
    ld(t0, Address(fp, reg2offset_in(src.first())));
    la(rHandle, Address(fp, reg2offset_in(src.first())));
    movz(rHandle, zr, t0);   // null oop -> null handle
  } else {
    // Oop is in a register: save it in the oop handle area
    const Register rOop = src.first()->as_Register();
    int oop_slot = -1;
    const Register jregs[] = { j_rarg0, j_rarg1, j_rarg2, j_rarg3, j_rarg4, j_rarg5, j_rarg6, j_rarg7 };
    for (int k = 0; k < 8; k++) {
      if (rOop == jregs[k]) oop_slot = k;
    }
    assert(oop_slot >= 0, "wrong register");
    oop_slot = oop_slot * VMRegImpl::slots_per_word + oop_handle_offset;
    int offset = oop_slot * VMRegImpl::stack_slot_size;

    map->set_oop(VMRegImpl::stack2reg(oop_slot));
    sd(rOop, Address(sp, offset));
    if (is_receiver) {
      *receiver_offset = offset;
    }
    // rHandle may be rOop: test rOop first, into t0
    mv(t0, rOop);
    la(rHandle, Address(sp, offset));
    movz(rHandle, zr, t0);
  }

  // If arg is on the stack then place it, otherwise it is already in the correct reg.
  if (dst.first()->is_stack()) {
    sd(rHandle, Address(sp, reg2offset_out(dst.first())));
  }
}

// ---- C1 support ------------------------------------------------------------------------

// riscv's frame shape: fp and ra at the top of the frame.
void MacroAssembler::build_frame(int framesize) {
  assert(framesize >= 2, "framesize must include space for FP/RA");
  assert(framesize % (2*wordSize) == 0, "must preserve 2*wordSize alignment");
  sub(sp, sp, framesize);
  sd(fp, Address(sp, framesize - 2 * wordSize));
  sd(ra, Address(sp, framesize - wordSize));
  if (PreserveFramePointer) { add(fp, sp, framesize); }
}

// Loads before raising sp (IRIX signal frames go right below sp).
void MacroAssembler::remove_frame(int framesize) {
  assert(framesize >= 2, "framesize must include space for FP/RA");
  assert(framesize % (2*wordSize) == 0, "must preserve 2*wordSize alignment");
  ld(fp, Address(sp, framesize - 2 * wordSize));
  ld(ra, Address(sp, framesize - wordSize));
  add(sp, sp, framesize);
}

void MacroAssembler::increment(const Address dst, int64_t value, Register tmp1, Register tmp2) {
  ld(tmp1, dst);
  add(tmp1, tmp1, value);
  sd(tmp1, dst);
}

// Zero len bytes (a nonzero multiple of 8) at addr; destroys len and tmp.
void MacroAssembler::zero_memory(Register addr, Register len, Register tmp) {
  assert_different_registers(addr, len, tmp, t0, t1);
  Label loop;
  mv(tmp, addr);
  bind(loop);
  sd(zr, Address(tmp, 0));
  addi(tmp, tmp, wordSize);
  subi(len, len, wordSize);
  bgtz(len, loop);
}

void MacroAssembler::get_thread(Register thread) {
  RegSet saved_regs = RegSet::of(v0, v1) + RegSet::range(a0, a7) + RegSet::range(t0, t3) +
                      RegSet::of(t8, ra) - thread;
  push_reg(saved_regs, sp);
  call_c(CAST_FROM_FN_PTR(address, Thread::current));
  if (thread != v0) {
    mv(thread, v0);
  }
  pop_reg(saved_regs, sp);
}

void MacroAssembler::reserved_stack_check() {
  // testing if reserved zone needs to be enabled
  Label no_reserved_zone_enabling;

  ld(t0, Address(xthread, JavaThread::reserved_stack_activation_offset()));
  bltu(sp, t0, no_reserved_zone_enabling);

  enter();   // RA and FP are live.
  mv(c_rarg0, xthread);
  rt_call(CAST_FROM_FN_PTR(address, SharedRuntime::enable_stack_reserved_zone));
  leave();

  // We have already removed our own frame. throw_delayed_StackOverflowError will think
  // that it's been called by our caller.
  far_jump(SharedRuntime::throw_delayed_StackOverflowError_entry());
  should_not_reach_here();

  bind(no_reserved_zone_enabling);
}

void MacroAssembler::get_polling_page(Register dest, relocInfo::relocType rtype) {
  ld(dest, Address(xthread, JavaThread::polling_page_offset()));
}

void MacroAssembler::read_polling_page(Register r, int32_t offset, relocInfo::relocType rtype) {
  relocate(rtype);
  lwu(zr, Address(r, offset));
}

address MacroAssembler::ic_call(address entry, jint method_index) {
  address mark = pc();
  RelocationHolder rh = virtual_call_Relocation::spec(mark, method_index);
  li48(t0, (int64_t)(intptr_t)Universe::non_oop_word());
  assert_cond(entry != nullptr);
  return reloc_call(Address(entry, rh));
}

void MacroAssembler::emit_static_call_stub() {
  // CompiledDirectCall::set_to_interpreted knows the exact layout of this stub.
  mov_metadata(xmethod, (Metadata*)nullptr);
  // Jump to the entry point of the c2i stub (NativeJump shape).
  far_jump((address)nullptr);
}

#define MIPS_FBRANCH(NAME, FMT, CMP_ORDERED, CMP_UNORD_NEG, SWAP_UNORD)                        \
  void MacroAssembler::NAME(FloatRegister a, FloatRegister b, Label& l, bool is_far, bool is_unordered) { \
    if (is_far && use_far_branches()) {                                                        \
      far_branch(l, [&](Label& t) { NAME(a, b, t, false, is_unordered); });                    \
      return;                                                                                  \
    }                                                                                          \
    if (is_unordered) {                                                                        \
      /* branch if the opposite (ordered) comparison fails: NaN or condition */                \
      c_##FMT(mips::CMP_UNORD_NEG, b, a);                                                      \
      bc1f(l);                                                                                 \
    } else {                                                                                   \
      c_##FMT(mips::CMP_ORDERED, a, b);                                                        \
      bc1t(l);                                                                                 \
    }                                                                                          \
  }
MIPS_FBRANCH(float_blt,  s, fc_olt, fc_ole, true)
MIPS_FBRANCH(float_ble,  s, fc_ole, fc_olt, true)
MIPS_FBRANCH(double_blt, d, fc_olt, fc_ole, true)
MIPS_FBRANCH(double_ble, d, fc_ole, fc_olt, true)
#undef MIPS_FBRANCH

void MacroAssembler::float_beq(FloatRegister a, FloatRegister b, Label& l, bool is_far, bool is_unordered) {
  if (is_far && use_far_branches()) { far_branch(l, [&](Label& t) { float_beq(a, b, t, false, is_unordered); }); return; }
  c_s(mips::fc_eq, a, b); bc1t(l);
}
void MacroAssembler::float_bne(FloatRegister a, FloatRegister b, Label& l, bool is_far, bool is_unordered) {
  if (is_far && use_far_branches()) { far_branch(l, [&](Label& t) { float_bne(a, b, t, false, is_unordered); }); return; }
  c_s(mips::fc_eq, a, b); bc1f(l);
}
void MacroAssembler::double_beq(FloatRegister a, FloatRegister b, Label& l, bool is_far, bool is_unordered) {
  if (is_far && use_far_branches()) { far_branch(l, [&](Label& t) { double_beq(a, b, t, false, is_unordered); }); return; }
  c_d(mips::fc_eq, a, b); bc1t(l);
}
void MacroAssembler::double_bne(FloatRegister a, FloatRegister b, Label& l, bool is_far, bool is_unordered) {
  if (is_far && use_far_branches()) { far_branch(l, [&](Label& t) { double_bne(a, b, t, false, is_unordered); }); return; }
  c_d(mips::fc_eq, a, b); bc1f(l);
}

static void atomic_xchg_impl(MacroAssembler* masm, bool wide, Register prev, Register newv, Register addr) {
  assert_different_registers(addr, newv, rscratch, rcall);
  Label retry;
  masm->sync();
  masm->bind(retry);
  if (wide) masm->lld(rscratch, Address(addr, 0)); else masm->ll(rscratch, Address(addr, 0));
  masm->mov(rcall, newv);
  if (wide) masm->scd(rcall, Address(addr, 0)); else masm->sc(rcall, Address(addr, 0));
  masm->beq(rcall, zr, retry);
  masm->sync();
  if (prev->is_valid()) {
    masm->mov(prev, rscratch);
  }
}

void MacroAssembler::atomic_xchg(Register prev, Register newv, Register addr)  { atomic_xchg_impl(this, true, prev, newv, addr); }
void MacroAssembler::atomic_xchgw(Register prev, Register newv, Register addr) { atomic_xchg_impl(this, false, prev, newv, addr); }

// From macroAssembler_riscv.cpp.
void MacroAssembler::lookup_interface_method_stub(Register recv_klass,
                                                  Register holder_klass,
                                                  Register resolved_klass,
                                                  Register method_result,
                                                  Register temp_itbl_klass,
                                                  Register scan_temp,
                                                  int itable_index,
                                                  Label& L_no_such_interface) {
  // 'method_result' is only used as output register at the very end of this method.
  // Until then we can reuse it as 'holder_offset'.
  Register holder_offset = method_result;
  assert_different_registers(resolved_klass, recv_klass, holder_klass, temp_itbl_klass, scan_temp, holder_offset);

  int vtable_start_offset_bytes = in_bytes(Klass::vtable_start_offset());
  int scan_step = itableOffsetEntry::size() * wordSize;
  int ioffset_bytes = in_bytes(itableOffsetEntry::interface_offset());
  int ooffset_bytes = in_bytes(itableOffsetEntry::offset_offset());
  int itmentry_off_bytes = in_bytes(itableMethodEntry::method_offset());
  const int vte_scale = exact_log2(vtableEntry::size_in_bytes());

  Label L_loop_search_resolved_entry, L_resolved_found, L_holder_found;

  lwu(scan_temp, Address(recv_klass, Klass::vtable_length_offset()));
  add(recv_klass, recv_klass, vtable_start_offset_bytes + ioffset_bytes);
  // itableOffsetEntry[] itable = recv_klass + Klass::vtable_start_offset()
  //                            + sizeof(vtableEntry) * (recv_klass->_vtable_len);
  // scan_temp = &(itable[0]._interface)
  // temp_itbl_klass = itable[0]._interface;
  shadd(scan_temp, scan_temp, recv_klass, scan_temp, vte_scale);
  ld(temp_itbl_klass, Address(scan_temp));
  mv(holder_offset, zr);

  // Initial checks:
  //   - if (holder_klass != resolved_klass), go to "scan for resolved"
  //   - if (itable[0] == holder_klass), shortcut to "holder found"
  //   - if (itable[0] == 0), no such interface
  bne(resolved_klass, holder_klass, L_loop_search_resolved_entry);
  beq(holder_klass, temp_itbl_klass, L_holder_found);
  beqz(temp_itbl_klass, L_no_such_interface);

  // Loop: Look for holder_klass record in itable
  //   do {
  //     temp_itbl_klass = *(scan_temp += scan_step);
  //     if (temp_itbl_klass == holder_klass) {
  //       goto L_holder_found; // Found!
  //     }
  //   } while (temp_itbl_klass != 0);
  //   goto L_no_such_interface // Not found.
  Label L_search_holder;
  bind(L_search_holder);
    add(scan_temp, scan_temp, scan_step);
    ld(temp_itbl_klass, Address(scan_temp));
    beq(holder_klass, temp_itbl_klass, L_holder_found);
    bnez(temp_itbl_klass, L_search_holder);

  j(L_no_such_interface);

  // Loop: Look for resolved_class record in itable
  //   while (true) {
  //     temp_itbl_klass = *(scan_temp += scan_step);
  //     if (temp_itbl_klass == 0) {
  //       goto L_no_such_interface;
  //     }
  //     if (temp_itbl_klass == resolved_klass) {
  //        goto L_resolved_found;  // Found!
  //     }
  //     if (temp_itbl_klass == holder_klass) {
  //        holder_offset = scan_temp;
  //     }
  //   }
  //
  Label L_loop_search_resolved;
  bind(L_loop_search_resolved);
    add(scan_temp, scan_temp, scan_step);
    ld(temp_itbl_klass, Address(scan_temp));
  bind(L_loop_search_resolved_entry);
    beqz(temp_itbl_klass, L_no_such_interface);
    beq(resolved_klass, temp_itbl_klass, L_resolved_found);
    bne(holder_klass, temp_itbl_klass, L_loop_search_resolved);
    mv(holder_offset, scan_temp);
    j(L_loop_search_resolved);

  // See if we already have a holder klass. If not, go and scan for it.
  bind(L_resolved_found);
  beqz(holder_offset, L_search_holder);
  mv(scan_temp, holder_offset);

  // Finally, scan_temp contains holder_klass vtable offset
  bind(L_holder_found);
  lwu(method_result, Address(scan_temp, ooffset_bytes - ioffset_bytes));
  add(recv_klass, recv_klass, itable_index * wordSize + itmentry_off_bytes
                              - vtable_start_offset_bytes - ioffset_bytes); // substract offsets to restore the original value of recv_klass
  add(method_result, recv_klass, method_result);
  ld(method_result, Address(method_result));
}


void MacroAssembler::java_div(Register rd, Register rs1, Register rs2, bool is_long, bool want_rem) {
  assert_different_registers(rs1, rscratch);
  assert_different_registers(rs2, rscratch);
  Label L_div, L_done;
  Assembler::daddiu(rscratch, zr, -1);
  bne(rs2, rscratch, L_div);
  if (want_rem) {
    Assembler::daddu(rd, zr, zr);
  } else if (is_long) {
    Assembler::dsubu(rd, zr, rs1);
  } else {
    Assembler::subu(rd, zr, rs1);     // sign-extended 32-bit result
  }
  b(L_done);
  bind(L_div);
  if (is_long) ddiv(rs1, rs2); else Assembler::div(rs1, rs2);
  if (want_rem) mfhi(rd); else mflo(rd);
  bind(L_done);
}

// ---- C2 vocabulary (riscv names) ------------------------------------------------------------

// riscv's conditional moves (its non-Zicond forms: a branch around a move).
void MacroAssembler::cmov_eq(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bne(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_ne(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  beq(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_le(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bgt(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_leu(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bgtu(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_ge(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  blt(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_geu(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bltu(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_lt(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bge(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_ltu(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bgeu(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_gt(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  ble(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_gtu(Register cmp1, Register cmp2, Register dst, Register src) {
  Label no_set;
  bleu(cmp1, cmp2, no_set);
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_cmp_fp_eq(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single) {
  Label no_set;
  if (is_single) {
    // jump if cmp1 != cmp2, including the case of NaN
    // fallthrough (i.e. move src to dst) if cmp1 == cmp2
    float_bne(cmp1, cmp2, no_set);
  } else {
    double_bne(cmp1, cmp2, no_set);
  }
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_cmp_fp_ne(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single) {
  Label no_set;
  if (is_single) {
    // jump if cmp1 == cmp2
    // fallthrough (i.e. move src to dst) if cmp1 != cmp2, including the case of NaN
    float_beq(cmp1, cmp2, no_set);
  } else {
    double_beq(cmp1, cmp2, no_set);
  }
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_cmp_fp_le(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single) {
  Label no_set;
  if (is_single) {
    // jump if cmp1 > cmp2
    // fallthrough (i.e. move src to dst) if cmp1 <= cmp2 or either is NaN
    float_bgt(cmp1, cmp2, no_set);
  } else {
    double_bgt(cmp1, cmp2, no_set);
  }
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_cmp_fp_ge(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single) {
  Label no_set;
  if (is_single) {
    // jump if cmp1 < cmp2 or either is NaN
    // fallthrough (i.e. move src to dst) if cmp1 >= cmp2
    float_blt(cmp1, cmp2, no_set, false, true);
  } else {
    double_blt(cmp1, cmp2, no_set, false, true);
  }
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_cmp_fp_lt(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single) {
  Label no_set;
  if (is_single) {
    // jump if cmp1 >= cmp2
    // fallthrough (i.e. move src to dst) if cmp1 < cmp2 or either is NaN
    float_bge(cmp1, cmp2, no_set);
  } else {
    double_bge(cmp1, cmp2, no_set);
  }
  mv(dst, src);
  bind(no_set);
}

void MacroAssembler::cmov_cmp_fp_gt(FloatRegister cmp1, FloatRegister cmp2, Register dst, Register src, bool is_single) {
  Label no_set;
  if (is_single) {
    // jump if cmp1 <= cmp2 or either is NaN
    // fallthrough (i.e. move src to dst) if cmp1 > cmp2
    float_ble(cmp1, cmp2, no_set, false, true);
  } else {
    double_ble(cmp1, cmp2, no_set, false, true);
  }
  mv(dst, src);
  bind(no_set);
}


// Unsigned three-way compares (CmpUL3 / CmpU3). 32-bit values are sign-extended, which keeps
// their unsigned order under a 64-bit sltu.
void MacroAssembler::cmp_ul2i(Register dst, Register src1, Register src2, Register tmp) {
  assert_different_registers(rscratch, src1, src2);
  sltu(rscratch, src1, src2);
  sltu(dst, src2, src1);
  dsubu(dst, dst, rscratch);
}

void MacroAssembler::cmp_uw2i(Register dst, Register src1, Register src2, Register tmp) {
  cmp_ul2i(dst, src1, src2, tmp);
}

// High halves of 64x64 multiplies (MulHiL / UMulHiL).
void MacroAssembler::mulh(Register rd, Register rs1, Register rs2)  { dmult(rs1, rs2);  mfhi(rd); }
void MacroAssembler::mulhu(Register rd, Register rs1, Register rs2) { dmultu(rs1, rs2); mfhi(rd); }

// Unsigned division (Integer/Long.divideUnsigned, remainderUnsigned; C2 checks for zero).
// The 32-bit forms sign-extend their result, as Java ints are kept.
void MacroAssembler::divuw(Register rd, Register rs1, Register rs2) { Assembler::divu(rs1, rs2); mflo(rd); sll(rd, rd, 0); }
void MacroAssembler::remuw(Register rd, Register rs1, Register rs2) { Assembler::divu(rs1, rs2); mfhi(rd); sll(rd, rd, 0); }
void MacroAssembler::divu(Register rd, Register rs1, Register rs2)  { ddivu(rs1, rs2); mflo(rd); }
void MacroAssembler::remu(Register rd, Register rs1, Register rs2)  { ddivu(rs1, rs2); mfhi(rd); }

// A weak CAS may fail spuriously; the strong one is fine.
void MacroAssembler::weak_cmpxchg(Register addr, Register expected, Register new_val,
                                  Assembler::operand_size size, Assembler::Aqrl acquire,
                                  Assembler::Aqrl release, Register result) {
  cmpxchg(addr, expected, new_val, size, acquire, release, result, true);
}

// Narrow oop / klass constants: lui; ori (relocInfo_mips.cpp patches this two-instruction
// form with the encoded value), then a zero extension: lui sign-extends bit 31, and with an
// unscaled heap below 4GB a narrow oop is the address itself.
void MacroAssembler::li32_narrow(Register dst, uint32_t value) {
  Assembler::lui(dst, (int16_t)(value >> 16));
  Assembler::ori(dst, dst, value & 0xffff);
}

void MacroAssembler::set_narrow_oop(Register dst, jobject obj) {
#ifdef ASSERT
  {
    ThreadInVMfromUnknown tiv;
    assert (UseCompressedOops, "should only be used for compressed oops");
    assert (Universe::heap() != nullptr, "java heap should be initialized");
    assert (oop_recorder() != nullptr, "this assembler needs an OopRecorder");
    assert(Universe::heap()->is_in(JNIHandles::resolve(obj)), "should be real oop");
  }
#endif
  int oop_index = oop_recorder()->find_index(obj);
  relocate(oop_Relocation::spec(oop_index));
  li32_narrow(dst, 0xDEADBEEF);      // the relocation fills it in when the code is installed
  zext(dst, dst, 32);                // narrow values are zero-extended (riscv does this too)
}

void MacroAssembler::set_narrow_klass(Register dst, Klass* k) {
  assert (UseCompressedClassPointers, "should only be used for compressed headers");
  assert (oop_recorder() != nullptr, "this assembler needs an OopRecorder");
  int index = oop_recorder()->find_index(k);
  relocate(metadata_Relocation::spec(index));
  narrowKlass nk = CompressedKlassPointers::encode(k);
  li32_narrow(dst, nk);
  // lui sign-extends: zero-extend only a value with bit 31 set. A klass never moves, so the
  // relocation never patches a different value in (it only rewrites the lui/ori pair).
  if ((nk & 0x80000000u) != 0) {
    zext(dst, dst, 32);
  }
}

// ClearArray: store zero doublewords. Returns the code position (riscv returns nullptr when
// a stub could not be emitted; there is none here).
// cnt % 4 words one at a time, then four per iteration; each loop's pointer step runs in its
// branch's delay slot. 7 instructions per 32 bytes (was 20); ptr and cnt are killed.
address MacroAssembler::zero_words(Register ptr, Register cnt) {
  assert_different_registers(ptr, cnt, rscratch);
  Label loop1, loop4, by4, done;
  Assembler::andi(rscratch, cnt, 3);
  beqz(rscratch, by4);
  bind(loop1);
  sd(zr, Address(ptr, 0));
  daddiu(rscratch, rscratch, -1);
  daddiu(cnt, cnt, -1);
  bnez(rscratch, loop1);
  into_delay_slot();
  daddiu(ptr, ptr, wordSize);
  bind(by4);
  beqz(cnt, done);
  bind(loop4);
  sd(zr, Address(ptr, 0));
  sd(zr, Address(ptr, wordSize));
  sd(zr, Address(ptr, 2 * wordSize));
  sd(zr, Address(ptr, 3 * wordSize));
  daddiu(cnt, cnt, -4);
  bnez(cnt, loop4);
  into_delay_slot();
  daddiu(ptr, ptr, 4 * wordSize);
  bind(done);
  return pc();
}

void MacroAssembler::zero_words(Register base, uint64_t cnt) {
  if (cnt <= 16) {
    for (uint64_t i = 0; i < cnt; i++) {
      sd(zr, Address(base, i * wordSize));
    }
    return;
  }
  // t0 / t1: the MacroAssembler temps C2 doesn't allocate; base is preserved.
  li(t0, (int64_t)cnt);
  mv(t1, base);
  zero_words(t1, t0);
}

// ---- debugging ------------------------------------------------------------------------------

// break 1, then the message's address as an aligned doubleword (the signal handler reads
// it, os_irix_mips.cpp). Never returns.
// break, then the message's address as two words (high, low). No alignment padding: C2
// sizes nodes in a scratch buffer, so a node's size must not depend on its position.
void MacroAssembler::stop(const char* msg) {
  break_(mips_break_stop);
  emit_int32((uint32_t)((uint64_t)(uintptr_t)msg >> 32));
  emit_int32((uint32_t)(uintptr_t)msg);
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
