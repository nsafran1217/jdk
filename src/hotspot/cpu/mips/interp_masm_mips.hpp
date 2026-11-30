/*
 * Copyright (c) 1997, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026, MIPS port contributors. All rights reserved.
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

#ifndef CPU_MIPS_INTERP_MASM_MIPS_HPP
#define CPU_MIPS_INTERP_MASM_MIPS_HPP

#include "asm/macroAssembler.hpp"
#include "interpreter/invocationCounter.hpp"
#include "runtime/frame.hpp"

// Interpreter-specific specialization of the assembler.
//
// Register state while executing bytecodes (FRAME-DESIGN.md 2.2):
//
//   fp        r4   frame pointer                         preserved
//   Rthread   r5   current JavaThread                    preserved
//   xbcp      r6   bytecode pointer                      preserved
//   esp      r7   expression stack top (the last pushed element, as on riscv)
//                                                        preserved
//   xlocals   r19  locals base                           reloaded after calls
//   xmethod   r14  current Method*                       reloaded after calls
//   xcpool    r15  ConstantPoolCache*                    reloaded after calls
//   Rtos/Ftos r8/f8  cached top-of-stack value
//
// Only r4-r7 survive a C call, so call_VM_base and call_VM_leaf_base here
// reload xlocals, xmethod and xcpool from the frame after every call into the
// VM -- not only xlocals as riscv must. This is the x86-32 discipline
// FRAME-DESIGN.md 2.3 describes, applied centrally so that no template has to
// remember it.
//
// The expression stack lives between esp and the monitor block; the machine
// sp sits below it with room for max_stack more slots plus the 16-byte psABI
// scratch area, so a C callee never writes into live interpreter state.

typedef ByteSize (*OffsetFunction)(uint);

class InterpreterMacroAssembler: public MacroAssembler {
 private:
  // Early dispatch: what dispatch_prolog loaded into b7, and the Assembler's
  // branch_reg_epoch() just after. dispatch_epilog branches through b7 only if
  // the epoch is unchanged (no call, no other b7 write) and state/step match.
  int      _early_dispatch_epoch = -1;
  TosState _early_dispatch_state = ilgl;
  int      _early_dispatch_step  = 0;

 protected:
  // Interpreter specific version of call_VM_base
  using MacroAssembler::call_VM_leaf_base;

  // MIPS: these must really override MacroAssembler's (hence `override`).
  // riscv declares its call_VM_leaf_base without the retaddr parameter, so it
  // silently does not override and MacroAssembler::call_VM_leaf never reaches
  // it -- harmless there, where xlocals is callee-saved, but here it skipped
  // reloading xlocals after every leaf call (seen on rx2800 as `this` reading
  // null after an f2i in HashMap.resize).
  virtual void call_VM_leaf_base(address entry_point,
                                 int number_of_arguments,
                                 Label* retaddr = nullptr) override;

  virtual void call_VM_base(Register oop_result,
                            Register java_thread,
                            Register last_java_sp,
                            address  entry_point,
                            int number_of_arguments,
                            bool check_exceptions) override;

  // base routine for all dispatches
  void dispatch_base(TosState state, address* table, bool verifyoop = true,
                     bool generate_poll = false, Register Rs = t0);

  // Reload the caller-saved interpreter state after a call into C.
  void restore_interpreter_state_after_call();

 public:
  InterpreterMacroAssembler(CodeBuffer* code) : MacroAssembler(code) {}

  void load_earlyret_value(TosState state);

  void jump_to_entry(address entry);

  virtual void check_and_handle_popframe(Register java_thread);
  virtual void check_and_handle_earlyret(Register java_thread);

  // Interpreter-specific registers
  void save_bcp() {
    sd(xbcp, Address(fp, frame::interpreter_frame_bcp_offset * wordSize));
  }

  void restore_bcp() {
    ld(xbcp, Address(fp, frame::interpreter_frame_bcp_offset * wordSize));
  }

  // The locals slot holds a word offset from fp (relativized, as on riscv).
  void restore_locals() {
    ld(xlocals, Address(fp, frame::interpreter_frame_locals_offset * wordSize));
    dsll(xlocals, xlocals, LogBytesPerWord);
    daddu(xlocals, xlocals, fp);
  }

  void restore_constant_pool_cache() {
    ld(xcpool, Address(fp, frame::interpreter_frame_cache_offset * wordSize));
  }

  void restore_method() {
    get_method(xmethod);
  }

  // The extended_sp slot holds a word offset from fp.
  void restore_sp_after_call() {
    ld(t1, Address(fp, frame::interpreter_frame_extended_sp_offset * wordSize));
    dsll(t1, t1, LogBytesPerWord);
    daddu(sp, t1, fp);
  }

  void check_extended_sp(const char* msg = "check extended SP");

  // Helpers for runtime call arguments/results
  void get_method(Register reg) {
    ld(reg, Address(fp, frame::interpreter_frame_method_offset * wordSize));
  }

  void get_const(Register reg) {
    get_method(reg);
    ld(reg, Address(reg, in_bytes(Method::const_offset())));
  }

  void get_constant_pool(Register reg) {
    get_const(reg);
    ld(reg, Address(reg, in_bytes(ConstMethod::constants_offset())));
  }

  void get_constant_pool_cache(Register reg) {
    get_constant_pool(reg);
    ld(reg, Address(reg, ConstantPool::cache_offset()));
  }

  void get_cpool_and_tags(Register cpool, Register tags) {
    get_constant_pool(cpool);
    ld(tags, Address(cpool, ConstantPool::tags_offset()));
  }

  void get_unsigned_2_byte_index_at_bcp(Register reg, int bcp_offset);
  void get_cache_index_at_bcp(Register index, Register tmp, int bcp_offset, size_t index_size = sizeof(u2));
  void get_method_counters(Register method, Register mcs, Label& skip);

  // Load cpool->resolved_references(index).
  void load_resolved_reference_at_index(Register result, Register index, Register tmp);

  // Load cpool->resolved_klass_at(index).
  void load_resolved_klass_at_offset(Register cpool, Register index, Register klass, Register temp);

  void pop_ptr(Register r = Rtos);
  void pop_i(Register r = Rtos);
  void pop_l(Register r = Rtos);
  void pop_f(FloatRegister r = Ftos);
  void pop_d(FloatRegister r = Ftos);
  void push_ptr(Register r = Rtos);
  void push_i(Register r = Rtos);
  void push_l(Register r = Rtos);
  void push_f(FloatRegister r = Ftos);
  void push_d(FloatRegister r = Ftos);

  void pop(TosState state); // transition vtos -> state
  void push(TosState state); // transition state -> vtos

  void empty_expression_stack() {
    ld(t1, Address(fp, frame::interpreter_frame_monitor_block_top_offset * wordSize));
    dsll(t1, t1, LogBytesPerWord);
    daddu(esp, t1, fp);
    // null last_sp until next java call
    sd(zr, Address(fp, frame::interpreter_frame_last_sp_offset * wordSize));
  }

  // Helpers for swap and dup
  void load_ptr(int n, Register val);
  void store_ptr(int n, Register val);

  // Load float value from 'address'. The value is loaded onto Ftos.
  void load_float(Address src);
  void load_double(Address src);

  // Generate a subtype check: branch to ok_is_subtype if sub_klass is
  // a subtype of super_klass (in Rtos).
  void gen_subtype_check(Register sub_klass, Label& ok_is_subtype);

  // Dispatching
  void dispatch_prolog(TosState state, int step = 0);
  void dispatch_epilog(TosState state, int step = 0);
  // dispatch via Rs (the bytecode, default t0)
  void dispatch_only(TosState state, bool generate_poll = false, Register Rs = t0);
  // dispatch normal table via Rs (assume Rs is loaded already)
  void dispatch_only_normal(TosState state, Register Rs = t0);
  void dispatch_only_noverify(TosState state, Register Rs = t0);
  // load t0 from [xbcp + step] and dispatch via t0
  void dispatch_next(TosState state, int step = 0, bool generate_poll = false);
  // load t0 from [xbcp] and dispatch via t0 and table
  void dispatch_via(TosState state, address* table);

  // jump to an invoked target
  void prepare_to_jump_from_interpreted();
  void jump_from_interpreted(Register method);

  // Returning from interpreted functions
  //
  // Removes the current activation (incl. unlocking of monitors)
  // and sets up the return address.  This code is also used for
  // exception unwindwing. In that case, we do not want to throw
  // IllegalMonitorStateExceptions, since that might get us into an
  // infinite rethrow exception loop.
  // Additionally this code is used for popFrame and earlyReturn.
  // In popFrame case we want to skip throwing an exception,
  // installing an exception, and notifying jvmdi.
  // In earlyReturn case we only want to skip throwing an exception
  // and installing an exception.
  void remove_activation(TosState state,
                         bool throw_monitor_exception = true,
                         bool install_monitor_exception = true,
                         bool notify_jvmdi = true);

  virtual void null_check(Register reg, int offset = -1) {
    MacroAssembler::null_check(reg, offset);
  }

  // Object locking. Milestone 1 always takes the runtime path
  // (InterpreterRuntime::monitorenter / monitorexit), which is correct under
  // every LockingMode; the inline lightweight-locking fast path comes later.
  void lock_object  (Register lock_reg);
  void unlock_object(Register lock_reg);

  // Interpreter profiling operations (MDO updates), after riscv. The method
  // data pointer lives in the frame's mdp slot and is reloaded by each
  // profile_* (test_method_data_pointer): nothing scratch survives a VM call.
  void set_method_data_pointer_for_bcp();
  void test_method_data_pointer(Register mdp, Label& zero_continue);
  void verify_method_data_pointer();

  void set_mdp_data_at(Register mdp_in, int constant, Register value);
  void increment_mdp_data_at(Register mdp_in, int constant);
  void increment_mdp_data_at(Register mdp_in, Register index, int constant);
  void increment_mask_and_jump(Address counter_addr,
                               int increment, Address mask,
                               Register tmp1, Register tmp2,
                               bool preloaded, Label* where);

  void set_mdp_flag_at(Register mdp_in, int flag_constant);
  void test_mdp_data_at(Register mdp_in, int offset, Register value,
                        Register test_value_out,
                        Label& not_equal_continue);

  void update_mdp_by_offset(Register mdp_in, int offset_of_offset);
  void update_mdp_by_offset(Register mdp_in, Register reg, int offset_of_disp);
  void update_mdp_by_constant(Register mdp_in, int constant);
  void update_mdp_for_ret(Register return_bci);

  // narrow int return value
  void narrow(Register result);

  void profile_taken_branch(Register mdp, Register bumped_count);
  void profile_not_taken_branch(Register mdp);
  void profile_call(Register mdp);
  void profile_final_call(Register mdp);
  void profile_virtual_call(Register receiver, Register mdp,
                            Register reg2,
                            bool receiver_can_be_null = false);
  void profile_ret(Register return_bci, Register mdp);
  void profile_null_seen(Register mdp);
  void profile_typecheck(Register mdp, Register klass, Register temp);
  void profile_typecheck_failed(Register mdp);
  void profile_switch_default(Register mdp);
  void profile_switch_case(Register index_in_scratch, Register mdp,
                           Register temp);

  typedef ByteSize (*OffsetFunction)(uint);
  void record_klass_in_profile_helper(Register receiver, Register mdp,
                                      Register reg2, Label& done);
  void record_item_in_profile_helper(Register item, Register mdp,
                                     Register reg2, int start_row, Label& done, int total_rows,
                                     OffsetFunction item_offset_fn, OffsetFunction item_count_offset_fn);
  void record_klass_in_profile(Register receiver, Register mdp, Register reg2);

  void profile_obj_type(Register obj, const Address& mdo_addr, Register tmp);
  void profile_arguments_type(Register mdp, Register callee, Register tmp, bool is_virtual);
  void profile_return_type(Register mdp, Register ret, Register tmp);
  void profile_parameters_type(Register mdp, Register tmp1, Register tmp2, Register tmp3);

  typedef enum { NotifyJVMTI, SkipNotifyJVMTI } NotifyMethodExitMode;

  // support for jvmti/dtrace
  void notify_method_entry();
  void notify_method_exit(TosState state, NotifyMethodExitMode mode);

  JFR_ONLY(void enter_jfr_critical_section();)
  JFR_ONLY(void leave_jfr_critical_section();)

  void load_resolved_indy_entry(Register cache, Register index);
  void load_field_entry(Register cache, Register index, int bcp_offset = 1);
  void load_method_entry(Register cache, Register index, int bcp_offset = 1);

#ifdef ASSERT
  void verify_access_flags(Register access_flags, uint32_t flag,
                           const char* msg, bool stop_by_hit = true);
  void verify_frame_setup();
#endif
};

#endif // CPU_MIPS_INTERP_MASM_MIPS_HPP
