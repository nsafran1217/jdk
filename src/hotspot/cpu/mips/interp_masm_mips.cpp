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


// InterpreterMacroAssembler for MIPS: the M1-1 scaffold. Every definition below is ported
// in M1-2 (JIT-SCOPE.md); the inline ones in interp_masm_mips.hpp already are.

#include "asm/macroAssembler.inline.hpp"
#include "interp_masm_mips.hpp"
#include "interpreter/interpreter.hpp"
#include "interpreter/interpreterRuntime.hpp"
#include "oops/method.hpp"
#include "oops/methodData.hpp"
#include "runtime/frame.inline.hpp"
#include "runtime/javaThread.hpp"

void InterpreterMacroAssembler::call_VM_leaf_base(address entry_point, int number_of_arguments, Label* retaddr) { Unimplemented(); }
void InterpreterMacroAssembler::call_VM_base(Register oop_result, Register java_thread, Register last_java_sp, address entry_point, int number_of_arguments, bool check_exceptions) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_base(TosState state, address* table, bool verifyoop, bool generate_poll, Register Rs) { Unimplemented(); }
void InterpreterMacroAssembler::restore_interpreter_state_after_call() { Unimplemented(); }
void InterpreterMacroAssembler::load_earlyret_value(TosState state) { Unimplemented(); }
void InterpreterMacroAssembler::jump_to_entry(address entry) { Unimplemented(); }
void InterpreterMacroAssembler::check_and_handle_popframe(Register java_thread) { Unimplemented(); }
void InterpreterMacroAssembler::check_and_handle_earlyret(Register java_thread) { Unimplemented(); }
void InterpreterMacroAssembler::check_extended_sp(const char* msg) { Unimplemented(); }
void InterpreterMacroAssembler::get_unsigned_2_byte_index_at_bcp(Register reg, int bcp_offset) { Unimplemented(); }
void InterpreterMacroAssembler::get_cache_index_at_bcp(Register index, Register tmp, int bcp_offset, size_t index_size) { Unimplemented(); }
void InterpreterMacroAssembler::get_method_counters(Register method, Register mcs, Label& skip) { Unimplemented(); }
void InterpreterMacroAssembler::load_resolved_reference_at_index(Register result, Register index, Register tmp) { Unimplemented(); }
void InterpreterMacroAssembler::load_resolved_klass_at_offset(Register cpool, Register index, Register klass, Register temp) { Unimplemented(); }
void InterpreterMacroAssembler::pop_ptr(Register r) { Unimplemented(); }
void InterpreterMacroAssembler::pop_i(Register r) { Unimplemented(); }
void InterpreterMacroAssembler::pop_l(Register r) { Unimplemented(); }
void InterpreterMacroAssembler::pop_f(FloatRegister r) { Unimplemented(); }
void InterpreterMacroAssembler::pop_d(FloatRegister r) { Unimplemented(); }
void InterpreterMacroAssembler::push_ptr(Register r) { Unimplemented(); }
void InterpreterMacroAssembler::push_i(Register r) { Unimplemented(); }
void InterpreterMacroAssembler::push_l(Register r) { Unimplemented(); }
void InterpreterMacroAssembler::push_f(FloatRegister r) { Unimplemented(); }
void InterpreterMacroAssembler::push_d(FloatRegister r) { Unimplemented(); }
void InterpreterMacroAssembler::pop(TosState state) { Unimplemented(); }
void InterpreterMacroAssembler::push(TosState state) { Unimplemented(); }
void InterpreterMacroAssembler::load_ptr(int n, Register val) { Unimplemented(); }
void InterpreterMacroAssembler::store_ptr(int n, Register val) { Unimplemented(); }
void InterpreterMacroAssembler::load_float(Address src) { Unimplemented(); }
void InterpreterMacroAssembler::load_double(Address src) { Unimplemented(); }
void InterpreterMacroAssembler::gen_subtype_check(Register sub_klass, Label& ok_is_subtype) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_prolog(TosState state, int step) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_epilog(TosState state, int step) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_only(TosState state, bool generate_poll, Register Rs) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_only_normal(TosState state, Register Rs) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_only_noverify(TosState state, Register Rs) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_next(TosState state, int step, bool generate_poll) { Unimplemented(); }
void InterpreterMacroAssembler::dispatch_via(TosState state, address* table) { Unimplemented(); }
void InterpreterMacroAssembler::prepare_to_jump_from_interpreted() { Unimplemented(); }
void InterpreterMacroAssembler::jump_from_interpreted(Register method) { Unimplemented(); }
void InterpreterMacroAssembler::remove_activation(TosState state, bool throw_monitor_exception, bool install_monitor_exception, bool notify_jvmdi) { Unimplemented(); }
void InterpreterMacroAssembler::lock_object(Register lock_reg) { Unimplemented(); }
void InterpreterMacroAssembler::unlock_object(Register lock_reg) { Unimplemented(); }
void InterpreterMacroAssembler::set_method_data_pointer_for_bcp() { Unimplemented(); }
void InterpreterMacroAssembler::test_method_data_pointer(Register mdp, Label& zero_continue) { Unimplemented(); }
void InterpreterMacroAssembler::verify_method_data_pointer() { Unimplemented(); }
void InterpreterMacroAssembler::set_mdp_data_at(Register mdp_in, int constant, Register value) { Unimplemented(); }
void InterpreterMacroAssembler::increment_mdp_data_at(Register mdp_in, int constant) { Unimplemented(); }
void InterpreterMacroAssembler::increment_mdp_data_at(Register mdp_in, Register index, int constant) { Unimplemented(); }
void InterpreterMacroAssembler::increment_mask_and_jump(Address counter_addr, int increment, Address mask, Register tmp1, Register tmp2, bool preloaded, Label* where) { Unimplemented(); }
void InterpreterMacroAssembler::set_mdp_flag_at(Register mdp_in, int flag_constant) { Unimplemented(); }
void InterpreterMacroAssembler::test_mdp_data_at(Register mdp_in, int offset, Register value, Register test_value_out, Label& not_equal_continue) { Unimplemented(); }
void InterpreterMacroAssembler::update_mdp_by_offset(Register mdp_in, int offset_of_offset) { Unimplemented(); }
void InterpreterMacroAssembler::update_mdp_by_offset(Register mdp_in, Register reg, int offset_of_disp) { Unimplemented(); }
void InterpreterMacroAssembler::update_mdp_by_constant(Register mdp_in, int constant) { Unimplemented(); }
void InterpreterMacroAssembler::update_mdp_for_ret(Register return_bci) { Unimplemented(); }
void InterpreterMacroAssembler::narrow(Register result) { Unimplemented(); }
void InterpreterMacroAssembler::profile_taken_branch(Register mdp, Register bumped_count) { Unimplemented(); }
void InterpreterMacroAssembler::profile_not_taken_branch(Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_call(Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_final_call(Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_virtual_call(Register receiver, Register mdp, Register reg2, bool receiver_can_be_null) { Unimplemented(); }
void InterpreterMacroAssembler::profile_ret(Register return_bci, Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_null_seen(Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_typecheck(Register mdp, Register klass, Register temp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_typecheck_failed(Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_switch_default(Register mdp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_switch_case(Register index_in_scratch, Register mdp, Register temp) { Unimplemented(); }
void InterpreterMacroAssembler::record_klass_in_profile_helper(Register receiver, Register mdp, Register reg2, Label& done) { Unimplemented(); }
void InterpreterMacroAssembler::record_item_in_profile_helper(Register item, Register mdp, Register reg2, int start_row, Label& done, int total_rows, OffsetFunction item_offset_fn, OffsetFunction item_count_offset_fn) { Unimplemented(); }
void InterpreterMacroAssembler::record_klass_in_profile(Register receiver, Register mdp, Register reg2) { Unimplemented(); }
void InterpreterMacroAssembler::profile_obj_type(Register obj, const Address& mdo_addr, Register tmp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_arguments_type(Register mdp, Register callee, Register tmp, bool is_virtual) { Unimplemented(); }
void InterpreterMacroAssembler::profile_return_type(Register mdp, Register ret, Register tmp) { Unimplemented(); }
void InterpreterMacroAssembler::profile_parameters_type(Register mdp, Register tmp1, Register tmp2, Register tmp3) { Unimplemented(); }
void InterpreterMacroAssembler::notify_method_entry() { Unimplemented(); }
void InterpreterMacroAssembler::notify_method_exit(TosState state, NotifyMethodExitMode mode) { Unimplemented(); }
void InterpreterMacroAssembler::load_resolved_indy_entry(Register cache, Register index) { Unimplemented(); }
void InterpreterMacroAssembler::load_field_entry(Register cache, Register index, int bcp_offset) { Unimplemented(); }
void InterpreterMacroAssembler::load_method_entry(Register cache, Register index, int bcp_offset) { Unimplemented(); }

#if INCLUDE_JFR
void InterpreterMacroAssembler::enter_jfr_critical_section() { Unimplemented(); }
void InterpreterMacroAssembler::leave_jfr_critical_section() { Unimplemented(); }
#endif

#ifdef ASSERT
void InterpreterMacroAssembler::verify_access_flags(Register access_flags, uint32_t flag, const char* msg, bool stop_by_hit) { Unimplemented(); }
void InterpreterMacroAssembler::verify_frame_setup() { Unimplemented(); }
#endif
