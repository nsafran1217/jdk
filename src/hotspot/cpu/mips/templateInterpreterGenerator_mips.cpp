/*
 * Copyright (c) 2003, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2014, 2020, Red Hat Inc. All rights reserved.
 * Copyright (c) 2020, 2022, Huawei Technologies Co., Ltd. All rights reserved.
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

#include "asm/macroAssembler.inline.hpp"
#include "classfile/javaClasses.hpp"
#include "compiler/disassembler.hpp"
#include "gc/shared/barrierSetAssembler.hpp"
#include "interpreter/bytecodeHistogram.hpp"
#include "interpreter/bytecodeTracer.hpp"
#include "interpreter/interp_masm.hpp"
#include "interpreter/interpreter.hpp"
#include "interpreter/interpreterRuntime.hpp"
#include "interpreter/templateInterpreterGenerator.hpp"
#include "interpreter/templateTable.hpp"
#include "memory/resourceArea.hpp"
#include "oops/arrayOop.hpp"
#include "oops/method.inline.hpp"
#include "oops/methodData.hpp"
#include "oops/oop.inline.hpp"
#include "oops/resolvedIndyEntry.hpp"
#include "oops/resolvedMethodEntry.hpp"
#include "prims/jvmtiExport.hpp"
#include "prims/jvmtiThreadState.hpp"
#include "runtime/arguments.hpp"
#include "runtime/deoptimization.hpp"
#include "runtime/frame.inline.hpp"
#include "runtime/globals.hpp"
#include "runtime/jniHandles.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubRoutines.hpp"
#include "runtime/synchronizer.hpp"
#include "runtime/timer.hpp"
#include "runtime/vframeArray.hpp"
#include "utilities/checkedCast.hpp"
#include "utilities/debug.hpp"
#include "utilities/powerOfTwo.hpp"
#include <sys/types.h>

#ifndef PRODUCT
#include "oops/method.hpp"
#endif // !PRODUCT

int TemplateInterpreter::InterpreterCodeSize = 256 * 1024;

#define __ Disassembler::hook<InterpreterMacroAssembler>(__FILE__, __LINE__, _masm)->


address TemplateInterpreterGenerator::generate_slow_signature_handler() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_slow_signature_handler)
}

address TemplateInterpreterGenerator::generate_math_entry(AbstractInterpreter::MethodKind kind) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_math_entry)
}

address TemplateInterpreterGenerator::generate_abstract_entry(void) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_abstract_entry)
}

address TemplateInterpreterGenerator::generate_StackOverflowError_handler() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_StackOverflowError_handler)
}

address TemplateInterpreterGenerator::generate_ArrayIndexOutOfBounds_handler() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_ArrayIndexOutOfBounds_handler)
}

address TemplateInterpreterGenerator::generate_ClassCastException_handler() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_ClassCastException_handler)
}

address TemplateInterpreterGenerator::generate_exception_handler_common(
  const char* name, const char* message, bool pass_oop) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_exception_handler_common)
}

address TemplateInterpreterGenerator::generate_return_entry_for(TosState state, int step, size_t index_size) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_return_entry_for)
}

address TemplateInterpreterGenerator::generate_deopt_entry_for(TosState state,
                                                               int step,
                                                               address continuation) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_deopt_entry_for)
}

address TemplateInterpreterGenerator::generate_result_handler_for(BasicType type) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_result_handler_for)
}

address TemplateInterpreterGenerator::generate_safept_entry_for(TosState state,
                                                                address runtime_entry) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_safept_entry_for)
}

address TemplateInterpreterGenerator::generate_cont_resume_interpreter_adapter() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_cont_resume_interpreter_adapter)
}




void TemplateInterpreterGenerator::generate_counter_incr(Label* overflow) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_counter_incr)
}

void TemplateInterpreterGenerator::generate_counter_overflow(Label& do_continue) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_counter_overflow)
}

void TemplateInterpreterGenerator::generate_stack_overflow_check(void) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_stack_overflow_check)
}

void TemplateInterpreterGenerator::lock_method() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::lock_method)
}

void TemplateInterpreterGenerator::generate_fixed_frame(bool native_call) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_fixed_frame)
}



address TemplateInterpreterGenerator::generate_Reference_get_entry(void) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_Reference_get_entry)
}

/**
 * Method entry for static native methods:
 *   int java.util.zip.CRC32.update(int crc, int b)
 */
address TemplateInterpreterGenerator::generate_CRC32_update_entry() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_CRC32_update_entry)
}

/**
 * Method entry for static native methods:
 *   int java.util.zip.CRC32.updateBytes(int crc, byte[] b, int off, int len)
 *   int java.util.zip.CRC32.updateByteBuffer(int crc, long buf, int off, int len)
 */
address TemplateInterpreterGenerator::generate_CRC32_updateBytes_entry(AbstractInterpreter::MethodKind kind) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_CRC32_updateBytes_entry)
}

/**
 * Method entry for intrinsic-candidate (non-native) methods:
 *   int java.util.zip.CRC32C.updateBytes(int crc, byte[] b, int off, int end)
 *   int java.util.zip.CRC32C.updateDirectByteBuffer(int crc, long buf, int off, int end)
 * Unlike CRC32, CRC32C does not have any methods marked as native
 * CRC32C also uses an "end" variable instead of the length variable CRC32 uses
 */
address TemplateInterpreterGenerator::generate_CRC32C_updateBytes_entry(AbstractInterpreter::MethodKind kind) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_CRC32C_updateBytes_entry)
}

address TemplateInterpreterGenerator::generate_Float_float16ToFloat_entry() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_Float_float16ToFloat_entry)
}
address TemplateInterpreterGenerator::generate_Float_floatToFloat16_entry() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_Float_floatToFloat16_entry)
}

void TemplateInterpreterGenerator::bang_stack_shadow_pages(bool native_call) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::bang_stack_shadow_pages)
}

address TemplateInterpreterGenerator::generate_native_entry(bool synchronized) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_native_entry)
}

address TemplateInterpreterGenerator::generate_normal_entry(bool synchronized) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_normal_entry)
}

address TemplateInterpreterGenerator::generate_currentThread() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_currentThread)
}


void TemplateInterpreterGenerator::generate_throw_exception() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_throw_exception)
}

address TemplateInterpreterGenerator::generate_earlyret_entry_for(TosState state)  {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_earlyret_entry_for)
}


void TemplateInterpreterGenerator::set_vtos_entry_points(Template* t,
                                                         address& bep,
                                                         address& cep,
                                                         address& sep,
                                                         address& aep,
                                                         address& iep,
                                                         address& lep,
                                                         address& fep,
                                                         address& dep,
                                                         address& vep) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::set_vtos_entry_points)
}


#ifndef PRODUCT
address TemplateInterpreterGenerator::generate_trace_code(TosState state) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::generate_trace_code)
}

void TemplateInterpreterGenerator::count_bytecode() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::count_bytecode)
}

void TemplateInterpreterGenerator::histogram_bytecode(Template* t) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::histogram_bytecode)
}

void TemplateInterpreterGenerator::histogram_bytecode_pair(Template* t) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::histogram_bytecode_pair)
}

void TemplateInterpreterGenerator::trace_bytecode(Template* t) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::trace_bytecode)
}

void TemplateInterpreterGenerator::stop_interpreter_at() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateInterpreterGenerator::stop_interpreter_at)
}

#endif // !PRODUCT
