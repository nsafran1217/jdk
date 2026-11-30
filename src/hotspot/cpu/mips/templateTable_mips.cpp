/*
 * Copyright (c) 2003, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2014, Red Hat Inc. All rights reserved.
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

#include "asm/macroAssembler.inline.hpp"
#include "compiler/disassembler.hpp"
#include "gc/shared/barrierSetAssembler.hpp"
#include "gc/shared/collectedHeap.hpp"
#include "gc/shared/tlab_globals.hpp"
#include "interpreter/interp_masm.hpp"
#include "interpreter/interpreter.hpp"
#include "interpreter/interpreterRuntime.hpp"
#include "interpreter/templateTable.hpp"
#include "memory/universe.hpp"
#include "oops/method.inline.hpp"
#include "oops/methodData.hpp"
#include "oops/objArrayKlass.hpp"
#include "oops/oop.inline.hpp"
#include "oops/resolvedFieldEntry.hpp"
#include "oops/resolvedIndyEntry.hpp"
#include "oops/resolvedMethodEntry.hpp"
#include "prims/jvmtiExport.hpp"
#include "prims/methodHandles.hpp"
#include "runtime/frame.inline.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubRoutines.hpp"
#include "runtime/synchronizer.hpp"
#include "utilities/powerOfTwo.hpp"

#define __ Disassembler::hook<InterpreterMacroAssembler>(__FILE__, __LINE__, _masm)->


static inline Address iaddress(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: iaddress)
}

static inline Address laddress(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: laddress)
}

static inline Address faddress(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: faddress)
}

static inline Address daddress(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: daddress)
}

static inline Address aaddress(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: aaddress)
}

static inline Address iaddress(Register r, Register temp, InterpreterMacroAssembler* _masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: iaddress)
}

static inline Address laddress(Register r, Register temp, InterpreterMacroAssembler* _masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: laddress)
}

static inline Address faddress(Register r, Register temp, InterpreterMacroAssembler* _masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: faddress)
}

static inline Address daddress(Register r, Register temp, InterpreterMacroAssembler* _masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: daddress)
}

static inline Address aaddress(Register r, Register temp, InterpreterMacroAssembler* _masm) {
  Unimplemented(); // MIPS: not yet ported (riscv: aaddress)
}

static inline Address at_rsp() {
  Unimplemented(); // MIPS: not yet ported (riscv: at_rsp)
}

static inline Address at_tos   () {
  Unimplemented(); // MIPS: not yet ported (riscv: at_tos)
}

static inline Address at_tos_p1() {
  Unimplemented(); // MIPS: not yet ported (riscv: at_tos_p1)
}

static inline Address at_tos_p2() {
  Unimplemented(); // MIPS: not yet ported (riscv: at_tos_p2)
}

static inline Address at_tos_p3() {
  Unimplemented(); // MIPS: not yet ported (riscv: at_tos_p3)
}

static inline Address at_tos_p4() {
  Unimplemented(); // MIPS: not yet ported (riscv: at_tos_p4)
}

static inline Address at_tos_p5() {
  Unimplemented(); // MIPS: not yet ported (riscv: at_tos_p5)
}

Address TemplateTable::at_bcp(int offset) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::at_bcp)
}

void TemplateTable::patch_bytecode(Bytecodes::Code bc, Register bc_reg,
                                   Register temp_reg, bool load_bc_into_bc_reg /*=true*/,
                                   int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::patch_bytecode)
}


void TemplateTable::nop() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::nop)
}

void TemplateTable::shouldnotreachhere() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::shouldnotreachhere)
}

void TemplateTable::aconst_null() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aconst_null)
}

void TemplateTable::iconst(int value) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iconst)
}

void TemplateTable::lconst(int value) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lconst)
}

void TemplateTable::fconst(int value) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fconst)
}

void TemplateTable::dconst(int value) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dconst)
}

void TemplateTable::bipush() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::bipush)
}

void TemplateTable::sipush() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::sipush)
}

void TemplateTable::ldc(LdcType type) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::ldc)
}

void TemplateTable::fast_aldc(LdcType type) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_aldc)
}

void TemplateTable::ldc2_w() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::ldc2_w)
}

void TemplateTable::condy_helper(Label& Done) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::condy_helper)
}

void TemplateTable::locals_index(Register reg, int offset) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::locals_index)
}

void TemplateTable::iload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iload)
}

void TemplateTable::nofast_iload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::nofast_iload)
}

void TemplateTable::iload_internal(RewriteControl rc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iload_internal)
}

void TemplateTable::fast_iload2() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_iload2)
}

void TemplateTable::fast_iload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_iload)
}

void TemplateTable::lload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lload)
}

void TemplateTable::fload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fload)
}

void TemplateTable::dload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dload)
}

void TemplateTable::aload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aload)
}

void TemplateTable::locals_index_wide(Register reg) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::locals_index_wide)
}

void TemplateTable::wide_iload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_iload)
}

void TemplateTable::wide_lload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_lload)
}

void TemplateTable::wide_fload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_fload)
}

void TemplateTable::wide_dload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_dload)
}

void TemplateTable::wide_aload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_aload)
}

void TemplateTable::index_check(Register array, Register index) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::index_check)
}

void TemplateTable::iaload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iaload)
}

void TemplateTable::laload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::laload)
}

void TemplateTable::faload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::faload)
}

void TemplateTable::daload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::daload)
}

void TemplateTable::aaload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aaload)
}

void TemplateTable::baload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::baload)
}

void TemplateTable::caload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::caload)
}

void TemplateTable::fast_icaload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_icaload)
}

void TemplateTable::saload() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::saload)
}

void TemplateTable::iload(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iload)
}

void TemplateTable::lload(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lload)
}

void TemplateTable::fload(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fload)
}

void TemplateTable::dload(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dload)
}

void TemplateTable::aload(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aload)
}

void TemplateTable::aload_0() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aload_0)
}

void TemplateTable::nofast_aload_0() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::nofast_aload_0)
}

void TemplateTable::aload_0_internal(RewriteControl rc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aload_0_internal)
}

void TemplateTable::istore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::istore)
}

void TemplateTable::lstore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lstore)
}

void TemplateTable::fstore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fstore)
}

void TemplateTable::dstore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dstore)
}

void TemplateTable::astore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::astore)
}

void TemplateTable::wide_istore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_istore)
}

void TemplateTable::wide_lstore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_lstore)
}

void TemplateTable::wide_fstore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_fstore)
}

void TemplateTable::wide_dstore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_dstore)
}

void TemplateTable::wide_astore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_astore)
}

void TemplateTable::iastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iastore)
}

void TemplateTable::lastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lastore)
}

void TemplateTable::fastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fastore)
}

void TemplateTable::dastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dastore)
}

void TemplateTable::aastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::aastore)
}

void TemplateTable::bastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::bastore)
}

void TemplateTable::castore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::castore)
}

void TemplateTable::sastore() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::sastore)
}

void TemplateTable::istore(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::istore)
}

void TemplateTable::lstore(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lstore)
}

void TemplateTable::fstore(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fstore)
}

void TemplateTable::dstore(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dstore)
}

void TemplateTable::astore(int n) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::astore)
}

void TemplateTable::pop() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::pop)
}

void TemplateTable::pop2() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::pop2)
}

void TemplateTable::dup() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dup)
}

void TemplateTable::dup_x1() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dup_x1)
}

void TemplateTable::dup_x2() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dup_x2)
}

void TemplateTable::dup2() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dup2)
}

void TemplateTable::dup2_x1() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dup2_x1)
}

void TemplateTable::dup2_x2() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dup2_x2)
}

void TemplateTable::swap() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::swap)
}

void TemplateTable::iop2(Operation op) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iop2)
}

void TemplateTable::lop2(Operation op) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lop2)
}

void TemplateTable::idiv() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::idiv)
}

void TemplateTable::irem() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::irem)
}

void TemplateTable::lmul() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lmul)
}

void TemplateTable::ldiv() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::ldiv)
}

void TemplateTable::lrem() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lrem)
}

void TemplateTable::lshl() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lshl)
}

void TemplateTable::lshr() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lshr)
}

void TemplateTable::lushr() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lushr)
}

void TemplateTable::fop2(Operation op) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fop2)
}

void TemplateTable::dop2(Operation op) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dop2)
}

void TemplateTable::ineg() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::ineg)
}

void TemplateTable::lneg() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lneg)
}

void TemplateTable::fneg() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fneg)
}

void TemplateTable::dneg() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::dneg)
}

void TemplateTable::iinc() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::iinc)
}

void TemplateTable::wide_iinc() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_iinc)
}

void TemplateTable::convert() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::convert)
}

void TemplateTable::lcmp() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lcmp)
}

void TemplateTable::float_cmp(bool is_float, int unordered_result) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::float_cmp)
}

void TemplateTable::branch(bool is_jsr, bool is_wide) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::branch)
}

void TemplateTable::if_0cmp(Condition cc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::if_0cmp)
}

void TemplateTable::if_icmp(Condition cc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::if_icmp)
}

void TemplateTable::if_nullcmp(Condition cc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::if_nullcmp)
}

void TemplateTable::if_acmp(Condition cc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::if_acmp)
}

void TemplateTable::ret() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::ret)
}

void TemplateTable::wide_ret() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide_ret)
}

void TemplateTable::tableswitch() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::tableswitch)
}

void TemplateTable::lookupswitch() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::lookupswitch)
}

void TemplateTable::fast_linearswitch() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_linearswitch)
}

void TemplateTable::fast_binaryswitch() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_binaryswitch)
}

void TemplateTable::_return(TosState state) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::_return)
}



void TemplateTable::resolve_cache_and_index_for_method(int byte_no,
                                                       Register Rcache,
                                                       Register index) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::resolve_cache_and_index_for_method)
}

void TemplateTable::resolve_cache_and_index_for_field(int byte_no,
                                            Register Rcache,
                                            Register index) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::resolve_cache_and_index_for_field)
}

void TemplateTable::load_resolved_field_entry(Register obj,
                                              Register cache,
                                              Register tos_state,
                                              Register offset,
                                              Register flags,
                                              bool is_static = false) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::load_resolved_field_entry)
}

void TemplateTable::load_resolved_method_entry_special_or_static(Register cache,
                                                                 Register method,
                                                                 Register flags) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::load_resolved_method_entry_special_or_static)
}

void TemplateTable::load_resolved_method_entry_handle(Register cache,
                                                      Register method,
                                                      Register ref_index,
                                                      Register flags) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::load_resolved_method_entry_handle)
}

void TemplateTable::load_resolved_method_entry_interface(Register cache,
                                                         Register klass,
                                                         Register method_or_table_index,
                                                         Register flags) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::load_resolved_method_entry_interface)
}

void TemplateTable::load_resolved_method_entry_virtual(Register cache,
                                                       Register method_or_table_index,
                                                       Register flags) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::load_resolved_method_entry_virtual)
}

void TemplateTable::load_invokedynamic_entry(Register method) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::load_invokedynamic_entry)
}

void TemplateTable::jvmti_post_field_access(Register cache, Register index,
                                            bool is_static, bool has_tos) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::jvmti_post_field_access)
}

void TemplateTable::pop_and_check_object(Register r) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::pop_and_check_object)
}

void TemplateTable::getfield_or_static(int byte_no, bool is_static, RewriteControl rc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::getfield_or_static)
}

void TemplateTable::getfield(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::getfield)
}

void TemplateTable::nofast_getfield(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::nofast_getfield)
}

void TemplateTable::getstatic(int byte_no)
{
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::getstatic)
}

void TemplateTable::jvmti_post_field_mod(Register cache, Register index, bool is_static) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::jvmti_post_field_mod)
}

void TemplateTable::putfield_or_static(int byte_no, bool is_static, RewriteControl rc) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::putfield_or_static)
}

void TemplateTable::putfield(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::putfield)
}

void TemplateTable::nofast_putfield(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::nofast_putfield)
}

void TemplateTable::putstatic(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::putstatic)
}

void TemplateTable::jvmti_post_fast_field_mod() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::jvmti_post_fast_field_mod)
}

void TemplateTable::fast_storefield(TosState state) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_storefield)
}

void TemplateTable::fast_accessfield(TosState state) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_accessfield)
}

void TemplateTable::fast_xaccess(TosState state) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_xaccess)
}


void TemplateTable::prepare_invoke(Register cache, Register recv) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::prepare_invoke)
}

void TemplateTable::invokevirtual_helper(Register index,
                                         Register recv,
                                         Register flags) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokevirtual_helper)
}

void TemplateTable::invokevirtual(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokevirtual)
}

void TemplateTable::invokespecial(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokespecial)
}

void TemplateTable::invokestatic(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokestatic)
}

void TemplateTable::fast_invokevfinal(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::fast_invokevfinal)
}

void TemplateTable::invokeinterface(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokeinterface)
}

void TemplateTable::invokehandle(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokehandle)
}

void TemplateTable::invokedynamic(int byte_no) {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::invokedynamic)
}


void TemplateTable::_new() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::_new)
}

void TemplateTable::newarray() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::newarray)
}

void TemplateTable::anewarray() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::anewarray)
}

void TemplateTable::arraylength() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::arraylength)
}

void TemplateTable::checkcast() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::checkcast)
}

void TemplateTable::instanceof() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::instanceof)
}


void TemplateTable::_breakpoint() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::_breakpoint)
}


void TemplateTable::athrow() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::athrow)
}


void TemplateTable::monitorenter() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::monitorenter)
}

void TemplateTable::monitorexit() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::monitorexit)
}

void TemplateTable::wide() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::wide)
}

void TemplateTable::multianewarray() {
  Unimplemented(); // MIPS: not yet ported (riscv: TemplateTable::multianewarray)
}
