/*
 * Copyright (c) 2003, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2014, 2020, Red Hat Inc. All rights reserved.
 * Copyright (c) 2020, 2023, Huawei Technologies Co., Ltd. All rights reserved.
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
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 *
 */

#include "asm/macroAssembler.hpp"
#include "asm/macroAssembler.inline.hpp"
#include "code/compiledIC.hpp"
#include "code/debugInfoRec.hpp"
#include "code/vtableStubs.hpp"
#include "compiler/oopMap.hpp"
#include "gc/shared/barrierSetAssembler.hpp"
#include "interpreter/interp_masm.hpp"
#include "interpreter/interpreter.hpp"
#include "logging/log.hpp"
#include "memory/resourceArea.hpp"
#include "nativeInst_mips.hpp"
#include "oops/klass.inline.hpp"
#include "oops/method.inline.hpp"
#include "prims/methodHandles.hpp"
#include "runtime/continuation.hpp"
#include "runtime/continuationEntry.inline.hpp"
#include "runtime/globals.hpp"
#include "runtime/jniHandles.hpp"
#include "runtime/safepointMechanism.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/signature.hpp"
#include "runtime/stubRoutines.hpp"
#include "runtime/timerTrace.hpp"
#include "runtime/vframeArray.hpp"
#include "utilities/align.hpp"
#include "utilities/formatBuffer.hpp"
#include "vmreg_mips.inline.hpp"
#ifdef COMPILER1
#include "c1/c1_Runtime1.hpp"
#endif
#ifdef COMPILER2
#include "adfiles/ad_mips.hpp"
#include "opto/runtime.hpp"
#endif
#if INCLUDE_JVMCI
#include "jvmci/jvmciJavaClasses.hpp"
#endif

#define __ masm->

#ifdef PRODUCT
#define BLOCK_COMMENT(str) /* nothing */
#else
#define BLOCK_COMMENT(str) __ block_comment(str)
#endif

const int StackAlignmentInSlots = StackAlignmentInBytes / VMRegImpl::stack_slot_size;

// Saves and restores every register around a call into the VM (safepoint and
// deoptimization blobs). The layout is defined when it's ported (M1-2).
class RegisterSaver {
 public:
  RegisterSaver(bool save_vectors) {}
  ~RegisterSaver() {}
  OopMap* save_live_registers(MacroAssembler* masm, int additional_frame_words, int* total_frame_words);
  void restore_live_registers(MacroAssembler* masm);
};

OopMap* RegisterSaver::save_live_registers(MacroAssembler* masm, int additional_frame_words, int* total_frame_words) {
  Unimplemented(); // MIPS: not yet ported (riscv: RegisterSaver::save_live_registers)
}

void RegisterSaver::restore_live_registers(MacroAssembler* masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: RegisterSaver::restore_live_registers)
}

bool SharedRuntime::is_wide_vector(int size) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::is_wide_vector)
}




int SharedRuntime::java_calling_convention(const BasicType *sig_bt,
                                           VMRegPair *regs,
                                           int total_args_passed) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::java_calling_convention)
}

static void patch_callers_callsite(MacroAssembler *masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: patch_callers_callsite)
}

static void gen_c2i_adapter(MacroAssembler *masm,
                            int total_args_passed,
                            int comp_args_on_stack,
                            const BasicType *sig_bt,
                            const VMRegPair *regs,
                            Label& skip_fixup) {
  Unimplemented(); // MIPS: not yet ported (riscv: gen_c2i_adapter)
}

void SharedRuntime::gen_i2c_adapter(MacroAssembler *masm,
                                    int total_args_passed,
                                    int comp_args_on_stack,
                                    const BasicType *sig_bt,
                                    const VMRegPair *regs) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::gen_i2c_adapter)
}


void SharedRuntime::generate_i2c2i_adapters(MacroAssembler *masm,
                                            int total_args_passed,
                                            int comp_args_on_stack,
                                            const BasicType *sig_bt,
                                            const VMRegPair *regs,
                                            AdapterHandlerEntry* handler) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_i2c2i_adapters)
}

int SharedRuntime::vector_calling_convention(VMRegPair *regs,
                                             uint num_bits,
                                             uint total_args_passed) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::vector_calling_convention)
}

int SharedRuntime::c_calling_convention(const BasicType *sig_bt,
                                         VMRegPair *regs,
                                         int total_args_passed) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::c_calling_convention)
}

void SharedRuntime::save_native_result(MacroAssembler *masm, BasicType ret_type, int frame_slots) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::save_native_result)
}

void SharedRuntime::restore_native_result(MacroAssembler *masm, BasicType ret_type, int frame_slots) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::restore_native_result)
}

static void save_args(MacroAssembler *masm, int arg_count, int first_arg, VMRegPair *args) {
  Unimplemented(); // MIPS: not yet ported (riscv: save_args)
}

static void restore_args(MacroAssembler *masm, int arg_count, int first_arg, VMRegPair *args) {
  Unimplemented(); // MIPS: not yet ported (riscv: restore_args)
}

static void verify_oop_args(MacroAssembler* masm,
                            const methodHandle& method,
                            const BasicType* sig_bt,
                            const VMRegPair* regs) {
  Unimplemented(); // MIPS: not yet ported (riscv: verify_oop_args)
}

static OopMap* continuation_enter_setup(MacroAssembler* masm, int& stack_slots) {
  Unimplemented(); // MIPS: not yet ported (riscv: continuation_enter_setup)
}

static void fill_continuation_entry(MacroAssembler* masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: fill_continuation_entry)
}

static void continuation_enter_cleanup(MacroAssembler* masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: continuation_enter_cleanup)
}

static void gen_continuation_enter(MacroAssembler* masm,
                                   const methodHandle& method,
                                   const BasicType* sig_bt,
                                   const VMRegPair* regs,
                                   int& exception_offset,
                                   OopMapSet*oop_maps,
                                   int& frame_complete,
                                   int& stack_slots,
                                   int& interpreted_entry_offset,
                                   int& compiled_entry_offset) {
  Unimplemented(); // MIPS: not yet ported (riscv: gen_continuation_enter)
}

static void gen_continuation_yield(MacroAssembler* masm,
                                   const methodHandle& method,
                                   const BasicType* sig_bt,
                                   const VMRegPair* regs,
                                   OopMapSet* oop_maps,
                                   int& frame_complete,
                                   int& stack_slots,
                                   int& compiled_entry_offset) {
  Unimplemented(); // MIPS: not yet ported (riscv: gen_continuation_yield)
}

void SharedRuntime::continuation_enter_cleanup(MacroAssembler* masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::continuation_enter_cleanup)
}

static void gen_special_dispatch(MacroAssembler* masm,
                                 const methodHandle& method,
                                 const BasicType* sig_bt,
                                 const VMRegPair* regs) {
  Unimplemented(); // MIPS: not yet ported (riscv: gen_special_dispatch)
}

nmethod* SharedRuntime::generate_native_wrapper(MacroAssembler* masm,
                                                const methodHandle& method,
                                                int compile_id,
                                                BasicType* in_sig_bt,
                                                VMRegPair* in_regs,
                                                BasicType ret_type) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_native_wrapper)
}

int Deoptimization::last_frame_adjust(int callee_parameters, int callee_locals) {
  Unimplemented(); // MIPS: not yet ported (riscv: Deoptimization::last_frame_adjust)
}

void SharedRuntime::generate_deopt_blob() {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_deopt_blob)
}

uint SharedRuntime::in_preserve_stack_slots() {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::in_preserve_stack_slots)
}

uint SharedRuntime::out_preserve_stack_slots() {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::out_preserve_stack_slots)
}

VMReg SharedRuntime::thread_register() {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::thread_register)
}

SafepointBlob* SharedRuntime::generate_handler_blob(SharedStubId id, address call_ptr) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_handler_blob)
}

RuntimeStub* SharedRuntime::generate_resolve_blob(SharedStubId id, address destination) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_resolve_blob)
}


RuntimeStub* SharedRuntime::generate_throw_exception(SharedStubId id, address runtime_entry) {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_throw_exception)
}

#if INCLUDE_JFR

static void jfr_prologue(address the_pc, MacroAssembler* masm, Register thread) {
  Unimplemented(); // MIPS: not yet ported (riscv: jfr_prologue)
}

static void jfr_epilogue(MacroAssembler* masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: jfr_epilogue)
}
RuntimeStub* SharedRuntime::generate_jfr_write_checkpoint() {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_jfr_write_checkpoint)
}

RuntimeStub* SharedRuntime::generate_jfr_return_lease() {
  Unimplemented(); // MIPS: not yet ported (riscv: SharedRuntime::generate_jfr_return_lease)
}

#endif // INCLUDE_JFR
