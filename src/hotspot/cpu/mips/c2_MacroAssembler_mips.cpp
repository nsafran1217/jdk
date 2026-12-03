/*
 * Copyright (c) 2020, 2025, Oracle and/or its affiliates. All rights reserved.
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

#include "asm/assembler.hpp"
#include "asm/assembler.inline.hpp"
#include "opto/c2_MacroAssembler.hpp"
#include "opto/compile.hpp"
#include "opto/intrinsicnode.hpp"
#include "opto/output.hpp"
#include "opto/subnode.hpp"
#include "runtime/stubRoutines.hpp"
#include "utilities/globalDefinitions.hpp"

#ifdef PRODUCT
#define BLOCK_COMMENT(str) /* nothing */
#define STOP(error) stop(error)
#else
#define BLOCK_COMMENT(str) block_comment(str)
#define STOP(error) block_comment(error); stop(error)
#endif

#define BIND(label) bind(label); BLOCK_COMMENT(#label ":")

void C2_MacroAssembler::fast_lock(Register objectReg, Register boxReg,
                                  Register tmp1Reg, Register tmp2Reg, Register tmp3Reg, Register tmp4Reg) {
  // Use cr register to indicate the fast_lock result: zero for success; non-zero for failure.
  Register flag = t1;
  Register oop = objectReg;
  Register box = boxReg;
  Register disp_hdr = tmp1Reg;
  Register tmp = tmp2Reg;
  Label object_has_monitor;
  // Finish fast lock successfully. MUST branch to with flag == 0
  Label locked;
  // Finish fast lock unsuccessfully. slow_path MUST branch to with flag != 0
  Label slow_path;

  assert(LockingMode != LM_LIGHTWEIGHT, "lightweight locking should use fast_lock_lightweight");
  assert_different_registers(oop, box, tmp, disp_hdr, flag, tmp3Reg, t0);

  mv(flag, 1);

  // Load markWord from object into displaced_header.
  ld(disp_hdr, Address(oop, oopDesc::mark_offset_in_bytes()));

  if (DiagnoseSyncOnValueBasedClasses != 0) {
    load_klass(tmp, oop);
    lbu(tmp, Address(tmp, Klass::misc_flags_offset()));
    test_bit(tmp, tmp, exact_log2(KlassFlags::_misc_is_value_based_class));
    bnez(tmp, slow_path);
  }

  // Check for existing monitor
  test_bit(tmp, disp_hdr, exact_log2(markWord::monitor_value));
  bnez(tmp, object_has_monitor);

  if (LockingMode == LM_MONITOR) {
    j(slow_path);
  } else {
    assert(LockingMode == LM_LEGACY, "must be");
    // Set tmp to be (markWord of object | UNLOCK_VALUE).
    ori(tmp, disp_hdr, markWord::unlocked_value);

    // Initialize the box. (Must happen before we update the object mark!)
    sd(tmp, Address(box, BasicLock::displaced_header_offset_in_bytes()));

    // Compare object markWord with an unlocked value (tmp) and if
    // equal exchange the stack address of our box with object markWord.
    // On failure disp_hdr contains the possibly locked markWord.
    cmpxchg(/*memory address*/oop, /*expected value*/tmp, /*new value*/box, Assembler::int64,
            Assembler::aq, Assembler::rl, /*result*/disp_hdr);
    beq(disp_hdr, tmp, locked);

    assert(oopDesc::mark_offset_in_bytes() == 0, "offset of _mark is not 0");

    // If the compare-and-exchange succeeded, then we found an unlocked
    // object, will have now locked it will continue at label locked
    // We did not see an unlocked object so try the fast recursive case.

    // Check if the owner is self by comparing the value in the
    // markWord of object (disp_hdr) with the stack pointer.
    sub(disp_hdr, disp_hdr, sp);
    mv(tmp, (intptr_t) (~(os::vm_page_size()-1) | (uintptr_t)markWord::lock_mask_in_place));
    // If (mark & lock_mask) == 0 and mark - sp < page_size, we are stack-locking and goto label
    // locked, hence we can store 0 as the displaced header in the box, which indicates that it
    // is a recursive lock.
    andr(tmp/*==0?*/, disp_hdr, tmp);
    sd(tmp/*==0, perhaps*/, Address(box, BasicLock::displaced_header_offset_in_bytes()));
    beqz(tmp, locked);
    j(slow_path);
  }

  // Handle existing monitor.
  bind(object_has_monitor);

  // Try to CAS owner (no owner => current thread's _monitor_owner_id).
  add(tmp, disp_hdr, (in_bytes(ObjectMonitor::owner_offset()) - markWord::monitor_value));
  Register tid = tmp4Reg;
  ld(tid, Address(xthread, JavaThread::monitor_owner_id_offset()));
  cmpxchg(/*memory address*/tmp, /*expected value*/zr, /*new value*/tid, Assembler::int64,
          Assembler::aq, Assembler::rl, /*result*/tmp3Reg); // cas succeeds if tmp3Reg == zr(expected)

  // Store a non-null value into the box to avoid looking like a re-entrant
  // lock. The fast-path monitor unlock code checks for
  // markWord::monitor_value so use markWord::unused_mark which has the
  // relevant bit set, and also matches ObjectSynchronizer::slow_enter.
  mv(tmp, (address)markWord::unused_mark().value());
  sd(tmp, Address(box, BasicLock::displaced_header_offset_in_bytes()));

  beqz(tmp3Reg, locked); // CAS success means locking succeeded

  bne(tmp3Reg, tid, slow_path); // Check for recursive locking

  // Recursive lock case
  increment(Address(disp_hdr, in_bytes(ObjectMonitor::recursions_offset()) - markWord::monitor_value), 1, tmp2Reg, tmp3Reg);

  bind(locked);
  mv(flag, zr);
  if (LockingMode == LM_LEGACY) {
    inc_held_monitor_count(t0);
  }

#ifdef ASSERT
  // Check that locked label is reached with flag == 0.
  Label flag_correct;
  beqz(flag, flag_correct);
  stop("Fast Lock Flag != 0");
#endif

  bind(slow_path);
#ifdef ASSERT
  // Check that slow_path label is reached with flag != 0.
  bnez(flag, flag_correct);
  stop("Fast Lock Flag == 0");
  bind(flag_correct);
#endif
  // C2 uses the value of flag (0 vs !0) to determine the continuation.
}

void C2_MacroAssembler::fast_unlock(Register objectReg, Register boxReg,
                                    Register tmp1Reg, Register tmp2Reg) {
  // Use cr register to indicate the fast_unlock result: zero for success; non-zero for failure.
  Register flag = t1;
  Register oop = objectReg;
  Register box = boxReg;
  Register disp_hdr = tmp1Reg;
  Register owner_addr = tmp1Reg;
  Register tmp = tmp2Reg;
  Label object_has_monitor;
  // Finish fast lock successfully. MUST branch to with flag == 0
  Label unlocked;
  // Finish fast lock unsuccessfully. slow_path MUST branch to with flag != 0
  Label slow_path;

  assert(LockingMode != LM_LIGHTWEIGHT, "lightweight locking should use fast_unlock_lightweight");
  assert_different_registers(oop, box, tmp, disp_hdr, flag, t0);

  mv(flag, 1);

  if (LockingMode == LM_LEGACY) {
    // Find the lock address and load the displaced header from the stack.
    ld(disp_hdr, Address(box, BasicLock::displaced_header_offset_in_bytes()));

    // If the displaced header is 0, we have a recursive unlock.
    beqz(disp_hdr, unlocked);
  }

  // Handle existing monitor.
  ld(tmp, Address(oop, oopDesc::mark_offset_in_bytes()));
  test_bit(t0, tmp, exact_log2(markWord::monitor_value));
  bnez(t0, object_has_monitor);

  if (LockingMode == LM_MONITOR) {
    j(slow_path);
  } else {
    assert(LockingMode == LM_LEGACY, "must be");
    // Check if it is still a light weight lock, this is true if we
    // see the stack address of the basicLock in the markWord of the
    // object.

    cmpxchg(/*memory address*/oop, /*expected value*/box, /*new value*/disp_hdr, Assembler::int64,
            Assembler::relaxed, Assembler::rl, /*result*/tmp);
    beq(box, tmp, unlocked); // box == tmp if cas succeeds
    j(slow_path);
  }

  assert(oopDesc::mark_offset_in_bytes() == 0, "offset of _mark is not 0");

  // Handle existing monitor.
  bind(object_has_monitor);
  subi(tmp, tmp, (int)markWord::monitor_value); // monitor
  ld(disp_hdr, Address(tmp, ObjectMonitor::recursions_offset()));

  Label notRecursive;
  beqz(disp_hdr, notRecursive); // Will be 0 if not recursive.

  // Recursive lock
  subi(disp_hdr, disp_hdr, 1);
  sd(disp_hdr, Address(tmp, ObjectMonitor::recursions_offset()));
  j(unlocked);

  bind(notRecursive);
  // Compute owner address.
  la(owner_addr, Address(tmp, ObjectMonitor::owner_offset()));

  // Set owner to null.
  // Release to satisfy the JMM
  membar(MacroAssembler::LoadStore | MacroAssembler::StoreStore);
  sd(zr, Address(owner_addr));
  // We need a full fence after clearing owner to avoid stranding.
  // StoreLoad achieves this.
  membar(StoreLoad);

  // Check if the entry_list is empty.
  ld(t0, Address(tmp, ObjectMonitor::entry_list_offset()));
  beqz(t0, unlocked); // If so we are done.

  // Check if there is a successor.
  ld(t0, Address(tmp, ObjectMonitor::succ_offset()));
  bnez(t0, unlocked); // If so we are done.

  // Save the monitor pointer in the current thread, so we can try to
  // reacquire the lock in SharedRuntime::monitor_exit_helper().
  sd(tmp, Address(xthread, JavaThread::unlocked_inflated_monitor_offset()));

  mv(flag, 1);
  j(slow_path);

  bind(unlocked);
  mv(flag, zr);
  if (LockingMode == LM_LEGACY) {
    dec_held_monitor_count(t0);
  }

#ifdef ASSERT
  // Check that unlocked label is reached with flag == 0.
  Label flag_correct;
  beqz(flag, flag_correct);
  stop("Fast Lock Flag != 0");
#endif

  bind(slow_path);
#ifdef ASSERT
  // Check that slow_path label is reached with flag != 0.
  bnez(flag, flag_correct);
  stop("Fast Lock Flag == 0");
  bind(flag_correct);
#endif
  // C2 uses the value of flag (0 vs !0) to determine the continuation.
}

void C2_MacroAssembler::fast_lock_lightweight(Register obj, Register box,
                                              Register tmp1, Register tmp2, Register tmp3, Register tmp4) {
  // Flag register, zero for success; non-zero for failure.
  Register flag = t1;

  assert(LockingMode == LM_LIGHTWEIGHT, "must be");
  assert_different_registers(obj, box, tmp1, tmp2, tmp3, tmp4, flag, t0);

  mv(flag, 1);

  // Handle inflated monitor.
  Label inflated;
  // Finish fast lock successfully. MUST branch to with flag == 0
  Label locked;
  // Finish fast lock unsuccessfully. slow_path MUST branch to with flag != 0
  Label slow_path;

  if (UseObjectMonitorTable) {
    // Clear cache in case fast locking succeeds or we need to take the slow-path.
    sd(zr, Address(box, BasicLock::object_monitor_cache_offset_in_bytes()));
  }

  if (DiagnoseSyncOnValueBasedClasses != 0) {
    load_klass(tmp1, obj);
    lbu(tmp1, Address(tmp1, Klass::misc_flags_offset()));
    test_bit(tmp1, tmp1, exact_log2(KlassFlags::_misc_is_value_based_class));
    bnez(tmp1, slow_path);
  }

  const Register tmp1_mark = tmp1;
  const Register tmp3_t = tmp3;

  { // Lightweight locking

    // Push lock to the lock stack and finish successfully. MUST branch to with flag == 0
    Label push;

    const Register tmp2_top = tmp2;

    // Check if lock-stack is full.
    lwu(tmp2_top, Address(xthread, JavaThread::lock_stack_top_offset()));
    mv(tmp3_t, (unsigned)LockStack::end_offset());
    bge(tmp2_top, tmp3_t, slow_path);

    // Check if recursive.
    add(tmp3_t, xthread, tmp2_top);
    ld(tmp3_t, Address(tmp3_t, -oopSize));
    beq(obj, tmp3_t, push);

    // Relaxed normal load to check for monitor. Optimization for monitor case.
    ld(tmp1_mark, Address(obj, oopDesc::mark_offset_in_bytes()));
    test_bit(tmp3_t, tmp1_mark, exact_log2(markWord::monitor_value));
    bnez(tmp3_t, inflated);

    // Not inflated
    assert(oopDesc::mark_offset_in_bytes() == 0, "required to avoid a la");

    // Try to lock. Transition lock-bits 0b01 => 0b00
    ori(tmp1_mark, tmp1_mark, markWord::unlocked_value);
    xori(tmp3_t, tmp1_mark, markWord::unlocked_value);
    cmpxchg(/*addr*/ obj, /*expected*/ tmp1_mark, /*new*/ tmp3_t, Assembler::int64,
            /*acquire*/ Assembler::aq, /*release*/ Assembler::relaxed, /*result*/ tmp3_t);
    bne(tmp1_mark, tmp3_t, slow_path);

    bind(push);
    // After successful lock, push object on lock-stack.
    add(tmp3_t, xthread, tmp2_top);
    sd(obj, Address(tmp3_t));
    addw(tmp2_top, tmp2_top, oopSize);
    sw(tmp2_top, Address(xthread, JavaThread::lock_stack_top_offset()));
    j(locked);
  }

  { // Handle inflated monitor.
    bind(inflated);

    const Register tmp1_monitor = tmp1;

    if (!UseObjectMonitorTable) {
      assert(tmp1_monitor == tmp1_mark, "should be the same here");
    } else {
      Label monitor_found;

      // Load cache address
      la(tmp3_t, Address(xthread, JavaThread::om_cache_oops_offset()));

      const int num_unrolled = 2;
      for (int i = 0; i < num_unrolled; i++) {
        ld(tmp1, Address(tmp3_t));
        beq(obj, tmp1, monitor_found);
        add(tmp3_t, tmp3_t, in_bytes(OMCache::oop_to_oop_difference()));
      }

      Label loop;

      // Search for obj in cache.
      bind(loop);

      // Check for match.
      ld(tmp1, Address(tmp3_t));
      beq(obj, tmp1, monitor_found);

      // Search until null encountered, guaranteed _null_sentinel at end.
      add(tmp3_t, tmp3_t, in_bytes(OMCache::oop_to_oop_difference()));
      bnez(tmp1, loop);
      // Cache Miss. Take the slowpath.
      j(slow_path);

      bind(monitor_found);
      ld(tmp1_monitor, Address(tmp3_t, OMCache::oop_to_monitor_difference()));
    }

    const Register tmp2_owner_addr = tmp2;
    const Register tmp3_owner = tmp3;

    const ByteSize monitor_tag = in_ByteSize(UseObjectMonitorTable ? 0 : checked_cast<int>(markWord::monitor_value));
    const Address owner_address(tmp1_monitor, ObjectMonitor::owner_offset() - monitor_tag);
    const Address recursions_address(tmp1_monitor, ObjectMonitor::recursions_offset() - monitor_tag);

    Label monitor_locked;

    // Compute owner address.
    la(tmp2_owner_addr, owner_address);

    // Try to CAS owner (no owner => current thread's _monitor_owner_id).
    Register tid = tmp4;
    ld(tid, Address(xthread, JavaThread::monitor_owner_id_offset()));
    cmpxchg(/*addr*/ tmp2_owner_addr, /*expected*/ zr, /*new*/ tid, Assembler::int64,
            /*acquire*/ Assembler::aq, /*release*/ Assembler::relaxed, /*result*/ tmp3_owner);
    beqz(tmp3_owner, monitor_locked);

    // Check if recursive.
    bne(tmp3_owner, tid, slow_path);

    // Recursive.
    increment(recursions_address, 1, tmp2, tmp3);

    bind(monitor_locked);
    if (UseObjectMonitorTable) {
      sd(tmp1_monitor, Address(box, BasicLock::object_monitor_cache_offset_in_bytes()));
    }
  }

  bind(locked);
  mv(flag, zr);

#ifdef ASSERT
  // Check that locked label is reached with flag == 0.
  Label flag_correct;
  beqz(flag, flag_correct);
  stop("Fast Lock Flag != 0");
#endif

  bind(slow_path);
#ifdef ASSERT
  // Check that slow_path label is reached with flag != 0.
  bnez(flag, flag_correct);
  stop("Fast Lock Flag == 0");
  bind(flag_correct);
#endif
  // C2 uses the value of flag (0 vs !0) to determine the continuation.
}

void C2_MacroAssembler::fast_unlock_lightweight(Register obj, Register box,
                                                Register tmp1, Register tmp2, Register tmp3) {
  // Flag register, zero for success; non-zero for failure.
  Register flag = t1;

  assert(LockingMode == LM_LIGHTWEIGHT, "must be");
  assert_different_registers(obj, box, tmp1, tmp2, tmp3, flag, t0);

  mv(flag, 1);

  // Handle inflated monitor.
  Label inflated, inflated_load_mark;
  // Finish fast unlock successfully. unlocked MUST branch to with flag == 0
  Label unlocked;
  // Finish fast unlock unsuccessfully. MUST branch to with flag != 0
  Label slow_path;

  const Register tmp1_mark = tmp1;
  const Register tmp2_top = tmp2;
  const Register tmp3_t = tmp3;

  { // Lightweight unlock
    Label push_and_slow_path;

    // Check if obj is top of lock-stack.
    lwu(tmp2_top, Address(xthread, JavaThread::lock_stack_top_offset()));
    subw(tmp2_top, tmp2_top, oopSize);
    add(tmp3_t, xthread, tmp2_top);
    ld(tmp3_t, Address(tmp3_t));
    // Top of lock stack was not obj. Must be monitor.
    bne(obj, tmp3_t, inflated_load_mark);

    // Pop lock-stack.
    DEBUG_ONLY(add(tmp3_t, xthread, tmp2_top);)
    DEBUG_ONLY(sd(zr, Address(tmp3_t));)
    sw(tmp2_top, Address(xthread, JavaThread::lock_stack_top_offset()));

    // Check if recursive.
    add(tmp3_t, xthread, tmp2_top);
    ld(tmp3_t, Address(tmp3_t, -oopSize));
    beq(obj, tmp3_t, unlocked);

    // Not recursive.
    // Load Mark.
    ld(tmp1_mark, Address(obj, oopDesc::mark_offset_in_bytes()));

    // Check header for monitor (0b10).
    // Because we got here by popping (meaning we pushed in locked)
    // there will be no monitor in the box. So we need to push back the obj
    // so that the runtime can fix any potential anonymous owner.
    test_bit(tmp3_t, tmp1_mark, exact_log2(markWord::monitor_value));
    bnez(tmp3_t, UseObjectMonitorTable ? push_and_slow_path : inflated);

    // Try to unlock. Transition lock bits 0b00 => 0b01
    assert(oopDesc::mark_offset_in_bytes() == 0, "required to avoid lea");
    ori(tmp3_t, tmp1_mark, markWord::unlocked_value);
    cmpxchg(/*addr*/ obj, /*expected*/ tmp1_mark, /*new*/ tmp3_t, Assembler::int64,
            /*acquire*/ Assembler::relaxed, /*release*/ Assembler::rl, /*result*/ tmp3_t);
    beq(tmp1_mark, tmp3_t, unlocked);

    bind(push_and_slow_path);
    // Compare and exchange failed.
    // Restore lock-stack and handle the unlock in runtime.
    DEBUG_ONLY(add(tmp3_t, xthread, tmp2_top);)
    DEBUG_ONLY(sd(obj, Address(tmp3_t));)
    addw(tmp2_top, tmp2_top, oopSize);
    sw(tmp2_top, Address(xthread, JavaThread::lock_stack_top_offset()));   // riscv: sd (an int field: big-endian needs sw)
    j(slow_path);
  }

  { // Handle inflated monitor.
    bind(inflated_load_mark);
    ld(tmp1_mark, Address(obj, oopDesc::mark_offset_in_bytes()));
#ifdef ASSERT
    test_bit(tmp3_t, tmp1_mark, exact_log2(markWord::monitor_value));
    bnez(tmp3_t, inflated);
    stop("Fast Unlock not monitor");
#endif

    bind(inflated);

#ifdef ASSERT
    Label check_done;
    subw(tmp2_top, tmp2_top, oopSize);
    mv(tmp3_t, in_bytes(JavaThread::lock_stack_base_offset()));
    blt(tmp2_top, tmp3_t, check_done);
    add(tmp3_t, xthread, tmp2_top);
    ld(tmp3_t, Address(tmp3_t));
    bne(obj, tmp3_t, inflated);
    stop("Fast Unlock lock on stack");
    bind(check_done);
#endif

    const Register tmp1_monitor = tmp1;

    if (!UseObjectMonitorTable) {
      assert(tmp1_monitor == tmp1_mark, "should be the same here");
      // Untag the monitor.
      subi(tmp1_monitor, tmp1_mark, (int)markWord::monitor_value);
    } else {
      ld(tmp1_monitor, Address(box, BasicLock::object_monitor_cache_offset_in_bytes()));
      // No valid pointer below alignof(ObjectMonitor*). Take the slow path.
      mv(tmp3_t, alignof(ObjectMonitor*));
      bltu(tmp1_monitor, tmp3_t, slow_path);
    }

    const Register tmp2_recursions = tmp2;
    Label not_recursive;

    // Check if recursive.
    ld(tmp2_recursions, Address(tmp1_monitor, ObjectMonitor::recursions_offset()));
    beqz(tmp2_recursions, not_recursive);

    // Recursive unlock.
    subi(tmp2_recursions, tmp2_recursions, 1);
    sd(tmp2_recursions, Address(tmp1_monitor, ObjectMonitor::recursions_offset()));
    j(unlocked);

    bind(not_recursive);

    const Register tmp2_owner_addr = tmp2;

    // Compute owner address.
    la(tmp2_owner_addr, Address(tmp1_monitor, ObjectMonitor::owner_offset()));

    // Set owner to null.
    // Release to satisfy the JMM
    membar(MacroAssembler::LoadStore | MacroAssembler::StoreStore);
    sd(zr, Address(tmp2_owner_addr));
    // We need a full fence after clearing owner to avoid stranding.
    // StoreLoad achieves this.
    membar(StoreLoad);

    // Check if the entry_list is empty.
    ld(t0, Address(tmp1_monitor, ObjectMonitor::entry_list_offset()));
    beqz(t0, unlocked); // If so we are done.

    // Check if there is a successor.
    ld(tmp3_t, Address(tmp1_monitor, ObjectMonitor::succ_offset()));
    bnez(tmp3_t, unlocked); // If so we are done.

    // Save the monitor pointer in the current thread, so we can try
    // to reacquire the lock in SharedRuntime::monitor_exit_helper().
    sd(tmp1_monitor, Address(xthread, JavaThread::unlocked_inflated_monitor_offset()));

    mv(flag, 1);
    j(slow_path);
  }

  bind(unlocked);
  mv(flag, zr);

#ifdef ASSERT
  // Check that unlocked label is reached with flag == 0.
  Label flag_correct;
  beqz(flag, flag_correct);
  stop("Fast Lock Flag != 0");
#endif

  bind(slow_path);
#ifdef ASSERT
  // Check that slow_path label is reached with flag != 0.
  bnez(flag, flag_correct);
  stop("Fast Lock Flag == 0");
  bind(flag_correct);
#endif
  // C2 uses the value of flag (0 vs !0) to determine the continuation.
}

// StringUTF16.indexOfChar / StringLatin1.indexOfChar. MIPS's own (riscv's word test can flag
// lanes after a match, which on big-endian come first in memory, and finds the match with a
// count of trailing zeros). Elements one at a time up to 8-byte alignment; then aligned words,
// each XORed with ch in every lane and tested exactly for a zero lane:
//   ~(((x & 0x7f..) + 0x7f..) | x | 0x7f..) != 0   (no carry crosses a lane);
// a word with a hit, and the last 0-7 bytes, go back to one element at a time.
void C2_MacroAssembler::string_indexof_char_short(Register str1, Register cnt1,
                                                  Register ch, Register result,
                                                  bool isL)
{
  ShouldNotCallThis();   // MIPS: string_indexof_char does it all
}

void C2_MacroAssembler::string_indexof_char(Register str1, Register cnt1,
                                            Register ch, Register result,
                                            Register tmp1, Register tmp2,
                                            Register tmp3, Register tmp4,
                                            bool isL)
{
  assert_different_registers(str1, cnt1, ch, result, tmp1, tmp2, tmp3, tmp4, t0, t1);
  Label ALIGN, WORDS_START, WORDS, ELEMS, FOUND, NOMATCH, DONE;
  const int elsize = isL ? 1 : 2;
  const Register start   = tmp4;
  const Register end     = cnt1;
  const Register pattern = tmp1;
  const Register mask    = tmp2;
  const Register wend    = tmp3;

  BLOCK_COMMENT("string_indexof_char {");
  mv(start, str1);
  if (!isL) {
    slli(end, cnt1, 1);
    add(end, str1, end);
  } else {
    add(end, str1, cnt1);
  }

  bind(ALIGN);                         // one element at a time up to an 8-byte boundary
  beq(str1, end, NOMATCH);
  andi(t0, str1, 7);
  beqz(t0, WORDS_START);
  isL ? lbu(t0, Address(str1, 0)) : lhu(t0, Address(str1, 0));
  beq(t0, ch, FOUND);
  addi(str1, str1, elsize);
  j(ALIGN);

  bind(WORDS_START);
  andi(wend, end, ~7);                 // aligned words up to here (str1 <= wend)
  beq(str1, wend, ELEMS);
  mv(pattern, ch);                     // ch in every lane
  if (isL) {
    slli(t0, pattern, 8);
    orr(pattern, pattern, t0);
  }
  slli(t0, pattern, 16);
  orr(pattern, pattern, t0);
  slli(t0, pattern, 32);
  orr(pattern, pattern, t0);
  mv(mask, (int64_t)(isL ? UCONST64(0x7f7f7f7f7f7f7f7f) : UCONST64(0x7fff7fff7fff7fff)));

  bind(WORDS);
  ld(t0, Address(str1, 0));
  xorr(t0, t0, pattern);               // a matching lane is now 0
  andr(t1, t0, mask);
  add(t1, t1, mask);
  orr(t1, t1, t0);
  nor_(t1, t1, mask);                  // the top bit of each zero lane
  bnez(t1, ELEMS);                     // a hit in this word: find it one element at a time
  addi(str1, str1, 8);
  bne(str1, wend, WORDS);

  bind(ELEMS);                         // one element at a time to the end
  beq(str1, end, NOMATCH);
  isL ? lbu(t0, Address(str1, 0)) : lhu(t0, Address(str1, 0));
  beq(t0, ch, FOUND);
  addi(str1, str1, elsize);
  j(ELEMS);

  bind(FOUND);
  sub(result, str1, start);
  if (!isL) {
    srai(result, result, 1);
  }
  j(DONE);

  bind(NOMATCH);
  mv(result, -1);

  bind(DONE);
  BLOCK_COMMENT("} string_indexof_char");
}

typedef void (MacroAssembler::* load_chr_insn)(Register rd, const Address &adr, Register temp);

// Search for needle in haystack and return index or -1
// v0: result
// a1: haystack
// a2: haystack_len
// a3: needle
// a4: needle_len
void C2_MacroAssembler::string_indexof(Register haystack, Register needle,
                                       Register haystack_len, Register needle_len,
                                       Register tmp1, Register tmp2,
                                       Register tmp3, Register tmp4,
                                       Register tmp5, Register tmp6,
                                       Register result, int ae)
{
  string_indexof_mips(haystack, needle, haystack_len, needle_len, 0,
                      tmp1, tmp2, tmp3, tmp4, tmp5, result, ae);
}

// string_indexof
// result: v0
// src: a1
// src_count: a2
// pattern: a3
// pattern_count: a4 or 1/2/3/4
void C2_MacroAssembler::string_indexof_linearscan(Register haystack, Register needle,
                                               Register haystack_len, Register needle_len,
                                               Register tmp1, Register tmp2,
                                               Register tmp3, Register tmp4,
                                               int needle_con_cnt, Register result, int ae)
{
  assert(needle_con_cnt >= 1 && needle_con_cnt <= 4, "a needle of 1-4 elements");
  string_indexof_mips(haystack, needle, haystack_len, noreg, needle_con_cnt,
                      tmp1, tmp2, tmp3, tmp4, noreg, result, ae);
}

// StringLatin1/StringUTF16.indexOf(haystack, needle): MIPS's own. The C2 node guarantees
// 1 <= needle_len <= haystack_len (both in elements); ae is LL, UU or UL (haystack UTF-16,
// needle Latin-1). The candidates for the needle's first element are scanned as
// string_indexof_char does (elements up to 8-byte alignment, then aligned words tested exactly
// for a lane equal to it); each candidate is then checked element by element (unrolled when
// the needle's length is a constant, needle_con > 0). A failed candidate resumes the scan at
// the next element.
void C2_MacroAssembler::string_indexof_mips(Register hay, Register needle,
                                            Register hay_len, Register needle_len, int needle_con,
                                            Register tmp1, Register tmp2, Register tmp3,
                                            Register tmp4, Register tmp5,
                                            Register result, int ae)
{
  assert(ae != StrIntrinsicNode::LU, "no LU indexOf");
  const bool hay_isL    = (ae == StrIntrinsicNode::LL);
  const bool needle_isL = (ae != StrIntrinsicNode::UU);
  const int hsize = hay_isL ? 1 : 2;
  const int nsize = needle_isL ? 1 : 2;
  const Register start   = result;      // the haystack's start, until the end
  const Register end     = hay_len;     // one past the last candidate
  const Register first   = tmp1;        // needle[0]
  const Register pattern = tmp2;        // first in every lane
  const Register mask    = tmp3;
  const Register wend    = tmp4;        // end of the aligned words
  const Register q       = tmp5;        // in the needle, while checking a candidate
  const Register qend    = needle_len;
  assert_different_registers(hay, needle, hay_len, tmp1, tmp2, tmp3, tmp4, result, t0, t1);
  if (needle_con == 0) {
    assert_different_registers(hay, needle, hay_len, needle_len, tmp1, tmp2, tmp3, tmp4, tmp5, result, t0, t1);
  }
  Label ALIGN, WORDS_START, WORDS, TAIL, HITWORD, CAND, CAND_LOOP, NEXT, FOUND, NOMATCH, DONE;

  auto load_h = [&](Register dst, Address a) { hay_isL ? lbu(dst, a) : lhu(dst, a); };
  auto load_n = [&](Register dst, Address a) { needle_isL ? lbu(dst, a) : lhu(dst, a); };

  BLOCK_COMMENT("string_indexof {");
  mv(start, hay);
  // end = hay + (hay_len - needle_len + 1) * hsize
  if (needle_con == 0) {
    sub(end, hay_len, needle_len);
  } else {
    subi(end, hay_len, needle_con);
  }
  addi(end, end, 1);
  blez(end, NOMATCH);
  if (!hay_isL) {
    slli(end, end, 1);
  }
  add(end, hay, end);
  if (needle_con == 0) {
    if (!needle_isL) {
      slli(qend, needle_len, 1);
      add(qend, needle, qend);
    } else {
      add(qend, needle, needle_len);
    }
  }
  load_n(first, Address(needle, 0));
  mv(pattern, first);                  // first in every lane
  if (hay_isL) {
    slli(t0, pattern, 8);
    orr(pattern, pattern, t0);
  }
  slli(t0, pattern, 16);
  orr(pattern, pattern, t0);
  slli(t0, pattern, 32);
  orr(pattern, pattern, t0);
  mv(mask, (int64_t)(hay_isL ? UCONST64(0x7f7f7f7f7f7f7f7f) : UCONST64(0x7fff7fff7fff7fff)));

  bind(ALIGN);                         // one element at a time up to an 8-byte boundary
  beq(hay, end, NOMATCH);
  andi(t0, hay, 7);
  beqz(t0, WORDS_START);
  load_h(t0, Address(hay, 0));
  beq(t0, first, CAND);
  bind(NEXT);
  addi(hay, hay, hsize);
  j(ALIGN);

  bind(WORDS_START);                   // hay is aligned and below end
  andi(wend, end, ~7);
  beq(hay, wend, TAIL);
  bind(WORDS);
  ld(t0, Address(hay, 0));
  xorr(t0, t0, pattern);               // a lane equal to first is now 0
  andr(t1, t0, mask);
  add(t1, t1, mask);
  orr(t1, t1, t0);
  nor_(t1, t1, mask);                  // the top bit of each zero lane
  bnez(t1, HITWORD);
  addi(hay, hay, 8);
  bne(hay, wend, WORDS);

  bind(TAIL);                          // the last 0-7 bytes of candidates
  beq(hay, end, NOMATCH);
  load_h(t0, Address(hay, 0));
  beq(t0, first, CAND);
  addi(hay, hay, hsize);
  j(TAIL);

  bind(HITWORD);                       // the word holds a candidate: find it
  load_h(t0, Address(hay, 0));
  beq(t0, first, CAND);
  addi(hay, hay, hsize);
  j(HITWORD);

  bind(CAND);                         // hay[0] == needle[0]: the rest?
  if (needle_con > 0) {
    for (int i = 1; i < needle_con; i++) {
      load_h(t0, Address(hay, i * hsize));
      load_n(t1, Address(needle, i * nsize));
      bne(t0, t1, NEXT);
    }
    j(FOUND);
  } else {
    addi(q, needle, nsize);
    beq(q, qend, FOUND);
    bind(CAND_LOOP);
    sub(t1, q, needle);                // the same element in hay
    if (hsize != nsize) {
      slli(t1, t1, 1);
    }
    add(t1, hay, t1);
    load_h(t0, Address(t1, 0));
    load_n(t1, Address(q, 0));
    bne(t0, t1, NEXT);
    addi(q, q, nsize);
    bne(q, qend, CAND_LOOP);
  }

  bind(FOUND);
  sub(result, hay, start);
  if (!hay_isL) {
    srai(result, result, 1);
  }
  j(DONE);

  bind(NOMATCH);
  mv(result, -1);

  bind(DONE);
  BLOCK_COMMENT("} string_indexof");
}



// StringLatin1/StringUTF16.compareTo: MIPS's own. The counts come in bytes; the result is
// the difference of the first differing elements, else of the lengths in elements. Same
// encodings compare aligned words (both arrays start at the same offset in their 8 bytes); a
// word that differs, and the last 0-7 bytes, are compared element by element (MIPS IV has no
// dclz to find the first difference in a word). Mixed encodings go element by element.
void C2_MacroAssembler::string_compare(Register str1, Register str2,
                                       Register cnt1, Register cnt2, Register result,
                                       Register tmp1, Register tmp2, Register tmp3,
                                       int ae)
{
  assert_different_registers(str1, str2, cnt1, cnt2, result, tmp1, tmp2, tmp3, t0, t1);
  const bool str1_isL = (ae == StrIntrinsicNode::LL || ae == StrIntrinsicNode::LU);
  const bool str2_isL = (ae == StrIntrinsicNode::LL || ae == StrIntrinsicNode::UL);
  const int size1 = str1_isL ? 1 : 2;
  const int size2 = str2_isL ? 1 : 2;
  const Register end1 = tmp1;          // str1 + the shorter length
  const Register wend = tmp2;
  Label MIN_OK, ALIGN, WORDS_START, WORDS, ELEMS, DONE;

  auto load1 = [&](Register dst, Address a) { str1_isL ? lbu(dst, a) : lhu(dst, a); };
  auto load2 = [&](Register dst, Address a) { str2_isL ? lbu(dst, a) : lhu(dst, a); };

  BLOCK_COMMENT("string_compare {");
  if (!str1_isL) {
    srai(cnt1, cnt1, 1);
  }
  if (!str2_isL) {
    srai(cnt2, cnt2, 1);
  }
  sub(result, cnt1, cnt2);             // the answer if one is a prefix of the other
  ble(cnt2, cnt1, MIN_OK);
  mv(cnt2, cnt1);                      // cnt2 = the shorter length
  bind(MIN_OK);
  if (!str1_isL) {
    slli(end1, cnt2, 1);
    add(end1, str1, end1);
  } else {
    add(end1, str1, cnt2);
  }

  if (str1_isL == str2_isL) {
#ifdef ASSERT
    Label align_ok;
    xorr(t0, str1, str2);
    andi(t0, t0, 7);
    beqz(t0, align_ok);
    stop("string_compare: different alignments");
    bind(align_ok);
#endif
    bind(ALIGN);                       // elements up to an 8-byte boundary
    beq(str1, end1, DONE);
    andi(t0, str1, 7);
    beqz(t0, WORDS_START);
    load1(t0, Address(str1, 0));
    load2(t1, Address(str2, 0));
    addi(str1, str1, size1);
    addi(str2, str2, size2);
    beq(t0, t1, ALIGN);
    sub(result, t0, t1);
    j(DONE);

    bind(WORDS_START);
    andi(wend, end1, ~7);
    beq(str1, wend, ELEMS);
    bind(WORDS);
    ld(t0, Address(str1, 0));
    ld(t1, Address(str2, 0));
    bne(t0, t1, ELEMS);                // the difference is in this word
    addi(str1, str1, 8);
    addi(str2, str2, 8);
    bne(str1, wend, WORDS);
  }

  bind(ELEMS);
  beq(str1, end1, DONE);
  load1(t0, Address(str1, 0));
  load2(t1, Address(str2, 0));
  addi(str1, str1, size1);
  addi(str2, str2, size2);
  beq(t0, t1, ELEMS);
  sub(result, t0, t1);

  bind(DONE);
  BLOCK_COMMENT("} string_compare");
}

void C2_MacroAssembler::arrays_equals(Register a1, Register a2,
                                      Register tmp1, Register tmp2, Register tmp3,
                                      Register result, int elem_size) {
  assert(elem_size == 1 || elem_size == 2, "must be char or byte");
  assert_different_registers(a1, a2, result, tmp1, tmp2, tmp3, t0);

  int elem_per_word = wordSize / elem_size;
  int log_elem_size = exact_log2(elem_size);
  int length_offset = arrayOopDesc::length_offset_in_bytes();
  int base_offset   = arrayOopDesc::base_offset_in_bytes(elem_size == 2 ? T_CHAR : T_BYTE);

  assert((base_offset % (UseCompactObjectHeaders ? 4 :
                         (UseCompressedClassPointers ? 8 : 4))) == 0, "Must be");

  Register cnt1 = tmp3;
  Register cnt2 = tmp1;  // cnt2 only used in array length compare
  Label DONE, SAME, NEXT_WORD, SHORT, TAIL03, TAIL01;

  BLOCK_COMMENT("arrays_equals {");

  // if (a1 == a2), return true
  beq(a1, a2, SAME);

  mv(result, false);
  // if (a1 == nullptr || a2 == nullptr)
  //     return false;
  beqz(a1, DONE);
  beqz(a2, DONE);

  // if (a1.length != a2.length)
  //      return false;
  lwu(cnt1, Address(a1, length_offset));
  lwu(cnt2, Address(a2, length_offset));
  bne(cnt1, cnt2, DONE);

  la(a1, Address(a1, base_offset));
  la(a2, Address(a2, base_offset));

  // Load 4 bytes once to compare for alignment before main loop.
  if (true /* MIPS: no unaligned accesses */ && (base_offset % 8) != 0) {
    subi(cnt1, cnt1, elem_per_word / 2);
    bltz(cnt1, TAIL03);
    lwu(tmp1, Address(a1));
    lwu(tmp2, Address(a2));
    addi(a1, a1, 4);
    addi(a2, a2, 4);
    bne(tmp1, tmp2, DONE);
  }

  // Check for short strings, i.e. smaller than wordSize.
  subi(cnt1, cnt1, elem_per_word);
  bltz(cnt1, SHORT);

#ifdef ASSERT
  if (true /* MIPS: no unaligned accesses */) {
    Label align_ok;
    orr(t0, a1, a2);
    andi(t0, t0, 0x7);
    beqz(t0, align_ok);
    stop("bad alignment");
    bind(align_ok);
  }
#endif

  // Main 8 byte comparison loop.
  bind(NEXT_WORD); {
    ld(tmp1, Address(a1));
    ld(tmp2, Address(a2));
    subi(cnt1, cnt1, elem_per_word);
    addi(a1, a1, wordSize);
    addi(a2, a2, wordSize);
    bne(tmp1, tmp2, DONE);
  } bgez(cnt1, NEXT_WORD);

  addi(tmp1, cnt1, elem_per_word);
  beqz(tmp1, SAME);

  bind(SHORT);
  test_bit(tmp1, cnt1, 2 - log_elem_size);
  beqz(tmp1, TAIL03); // 0-7 bytes left.
  {
    lwu(tmp1, Address(a1));
    lwu(tmp2, Address(a2));
    addi(a1, a1, 4);
    addi(a2, a2, 4);
    bne(tmp1, tmp2, DONE);
  }

  bind(TAIL03);
  test_bit(tmp1, cnt1, 1 - log_elem_size);
  beqz(tmp1, TAIL01); // 0-3 bytes left.
  {
    lhu(tmp1, Address(a1));
    lhu(tmp2, Address(a2));
    addi(a1, a1, 2);
    addi(a2, a2, 2);
    bne(tmp1, tmp2, DONE);
  }

  bind(TAIL01);
  if (elem_size == 1) { // Only needed when comparing byte arrays.
    test_bit(tmp1, cnt1, 0);
    beqz(tmp1, SAME); // 0-1 bytes left.
    {
      lbu(tmp1, Address(a1));
      lbu(tmp2, Address(a2));
      bne(tmp1, tmp2, DONE);
    }
  }

  bind(SAME);
  mv(result, true);
  // That's it.
  bind(DONE);

  BLOCK_COMMENT("} arrays_equals");
}

// StringCoding.countPositives(ba, off, len): the number of leading non-negative bytes. Its
// contract allows any smaller count once the range holds a negative byte; this returns the
// count up to the 8-byte word holding the first one. Bytes one at a time up to 8-byte
// alignment, then aligned words tested against 0x80 in every byte, then the tail.
void C2_MacroAssembler::count_positives(Register ary, Register len, Register result,
                                        Register tmp1, Register tmp2) {
  assert_different_registers(ary, len, result, tmp1, tmp2, t0);
  Label ALIGN, WORDS_START, WORDS, TAIL, FOUND, DONE;

  BLOCK_COMMENT("count_positives {");
  mv(result, len);              // the answer if no byte is negative

  bind(ALIGN);                  // single bytes up to an 8-byte boundary
  andi(t0, ary, 7);
  beqz(t0, WORDS_START);
  beqz(len, DONE);
  lb(t0, Address(ary, 0));
  bltz(t0, FOUND);
  addi(ary, ary, 1);
  subi(len, len, 1);
  j(ALIGN);

  bind(WORDS_START);
  mv(tmp2, (int64_t)0x8080808080808080ULL);
  bind(WORDS);                  // aligned words while 8 or more bytes are left
  subi(t0, len, 8);
  bltz(t0, TAIL);
  ld(tmp1, Address(ary, 0));
  andr(tmp1, tmp1, tmp2);
  bnez(tmp1, FOUND);            // a negative byte in this word
  addi(ary, ary, 8);
  mv(len, t0);
  j(WORDS);

  bind(TAIL);                   // the last 0-7 bytes
  beqz(len, DONE);
  lb(t0, Address(ary, 0));
  bltz(t0, FOUND);
  addi(ary, ary, 1);
  subi(len, len, 1);
  j(TAIL);

  bind(FOUND);
  sub(result, result, len);     // bytes before the byte (or word) that holds a negative one
  sext(result, result, 32);
  bind(DONE);
  BLOCK_COMMENT("} count_positives");
}

// StringUTF16.compress (StrCompressedCopy) and the ISO-8859-1/ASCII encoders (EncodeISOArray):
// copy chars to bytes while each is <= limit (0xff, or 0x7f for ASCII); result = the number
// copied (len if all were). One char at a time until src is 8-byte aligned; then, if dst is
// 4-byte aligned, 4 chars per ld/sw (big-endian: 00c0 00c1 00c2 00c3 -> c0c1c2c3); a word
// holding a char over the limit, and the tail, go back to single chars.
void C2_MacroAssembler::char_array_compress_mips(Register src, Register dst, Register len,
                                                 Register result, Register tmp1, Register tmp2,
                                                 bool ascii) {
  assert_different_registers(src, dst, len, result, tmp1, tmp2, t0);
  Label ALIGN, WORDS_START, WORDS, ELEMS, END;
  const int limit = ascii ? 0x7f : 0xff;

  BLOCK_COMMENT("char_array_compress {");
  mv(result, len);

  bind(ALIGN);                  // single chars up to an 8-byte boundary of src
  andi(t0, src, 7);
  beqz(t0, WORDS_START);
  beqz(len, END);
  lhu(tmp1, Address(src, 0));
  subi(t0, tmp1, limit + 1);
  bgez(t0, END);                // char > limit: stop before it
  sb(tmp1, Address(dst, 0));
  addi(src, src, 2);
  addi(dst, dst, 1);
  subi(len, len, 1);
  j(ALIGN);

  bind(WORDS_START);
  andi(t0, dst, 3);
  bnez(t0, ELEMS);              // dst not co-aligned: single chars
  mv(tmp2, ascii ? (int64_t)0xff80ff80ff80ff80ULL : (int64_t)0xff00ff00ff00ff00ULL);
  bind(WORDS);                  // 4 chars at a time while 4 or more are left
  subi(t0, len, 4);
  bltz(t0, ELEMS);
  ld(tmp1, Address(src, 0));
  andr(t0, tmp1, tmp2);
  bnez(t0, ELEMS);              // a char over the limit in this word: find it one by one
  srli(t0, tmp1, 8);
  orr(tmp1, tmp1, t0);          // 00 c0 c0 c1 c1 c2 c2 c3
  srli(t0, tmp1, 32);
  slli(t0, t0, 16);             // c0 c1 in bits 16-31 (bits above: ignored by sw)
  andi(tmp1, tmp1, 0xffff);     // c2 c3
  orr(tmp1, tmp1, t0);
  sw(tmp1, Address(dst, 0));
  addi(src, src, 8);
  addi(dst, dst, 4);
  subi(len, len, 4);
  j(WORDS);

  bind(ELEMS);                  // single chars to the end or to a char over the limit
  beqz(len, END);
  lhu(tmp1, Address(src, 0));
  subi(t0, tmp1, limit + 1);
  bgez(t0, END);
  sb(tmp1, Address(dst, 0));
  addi(src, src, 2);
  addi(dst, dst, 1);
  subi(len, len, 1);
  j(ELEMS);

  bind(END);
  sub(result, result, len);     // chars copied: all but the len not done
  sext(result, result, 32);
  BLOCK_COMMENT("} char_array_compress");
}

// StringLatin1.inflate (StrInflatedCopy): bytes to chars (zero-extended). One byte at a time
// until dst is 8-byte aligned; then, if src is 4-byte aligned, 4 bytes per lwu/sd
// (b0b1b2b3 -> 00b0 00b1 00b2 00b3); the tail one at a time.
void C2_MacroAssembler::byte_array_inflate_mips(Register src, Register dst, Register len,
                                                Register tmp1, Register tmp2, Register tmp3) {
  assert_different_registers(src, dst, len, tmp1, tmp2, tmp3, t0);
  Label ALIGN, WORDS_START, WORDS, ELEMS, DONE;

  BLOCK_COMMENT("byte_array_inflate {");
  bind(ALIGN);                  // single bytes up to an 8-byte boundary of dst
  andi(t0, dst, 7);
  beqz(t0, WORDS_START);
  beqz(len, DONE);
  lbu(t0, Address(src, 0));
  sh(t0, Address(dst, 0));
  addi(src, src, 1);
  addi(dst, dst, 2);
  subi(len, len, 1);
  j(ALIGN);

  bind(WORDS_START);
  andi(t0, src, 3);
  bnez(t0, ELEMS);              // src not co-aligned: single bytes
  mv(tmp2, (int64_t)0x0000ffff0000ffffULL);
  mv(tmp3, (int64_t)0x00ff00ff00ff00ffULL);
  bind(WORDS);                  // 4 bytes at a time while 4 or more are left
  subi(t0, len, 4);
  bltz(t0, ELEMS);
  lwu(tmp1, Address(src, 0));   // b0 b1 b2 b3, zero-extended
  slli(t0, tmp1, 16);
  orr(tmp1, tmp1, t0);
  andr(tmp1, tmp1, tmp2);       // 00 00 b0 b1 00 00 b2 b3
  slli(t0, tmp1, 8);
  orr(tmp1, tmp1, t0);
  andr(tmp1, tmp1, tmp3);       // 00 b0 00 b1 00 b2 00 b3
  sd(tmp1, Address(dst, 0));
  addi(src, src, 4);
  addi(dst, dst, 8);
  subi(len, len, 4);
  j(WORDS);

  bind(ELEMS);                  // the tail
  beqz(len, DONE);
  lbu(t0, Address(src, 0));
  sh(t0, Address(dst, 0));
  addi(src, src, 1);
  addi(dst, dst, 2);
  subi(len, len, 1);
  j(ELEMS);

  bind(DONE);
  BLOCK_COMMENT("} byte_array_inflate");
}

// Compare Strings

// For Strings we're passed the address of the first characters in a1 and a2
// and the length in cnt1. There are two implementations.
// For arrays >= 8 bytes, all comparisons (except for the tail) are performed
// 8 bytes at a time. For the tail, we compare a halfword, then a short, and then a byte.
// For strings < 8 bytes, we compare a halfword, then a short, and then a byte.

void C2_MacroAssembler::string_equals(Register a1, Register a2,
                                      Register result, Register cnt1)
{
  Label SAME, DONE, SHORT, NEXT_WORD, TAIL03, TAIL01;
  Register tmp1 = t0;
  Register tmp2 = t1;

  assert_different_registers(a1, a2, result, cnt1, tmp1, tmp2);

  int base_offset = arrayOopDesc::base_offset_in_bytes(T_BYTE);

  assert((base_offset % (UseCompactObjectHeaders ? 4 :
                         (UseCompressedClassPointers ? 8 : 4))) == 0, "Must be");

  BLOCK_COMMENT("string_equals {");

  mv(result, false);

  // Load 4 bytes once to compare for alignment before main loop.
  if (true /* MIPS: no unaligned accesses */ && (base_offset % 8) != 0) {
    subi(cnt1, cnt1, 4);
    bltz(cnt1, TAIL03);
    lwu(tmp1, Address(a1));
    lwu(tmp2, Address(a2));
    addi(a1, a1, 4);
    addi(a2, a2, 4);
    bne(tmp1, tmp2, DONE);
  }

  // Check for short strings, i.e. smaller than wordSize.
  subi(cnt1, cnt1, wordSize);
  bltz(cnt1, SHORT);

#ifdef ASSERT
  if (true /* MIPS: no unaligned accesses */) {
    Label align_ok;
    orr(t0, a1, a2);
    andi(t0, t0, 0x7);
    beqz(t0, align_ok);
    stop("bad alignment");
    bind(align_ok);
  }
#endif

  // Main 8 byte comparison loop.
  bind(NEXT_WORD); {
    ld(tmp1, Address(a1));
    ld(tmp2, Address(a2));
    subi(cnt1, cnt1, wordSize);
    addi(a1, a1, wordSize);
    addi(a2, a2, wordSize);
    bne(tmp1, tmp2, DONE);
  } bgez(cnt1, NEXT_WORD);

  addi(tmp1, cnt1, wordSize);
  beqz(tmp1, SAME);

  bind(SHORT);
  // 0-7 bytes left.
  test_bit(tmp1, cnt1, 2);
  beqz(tmp1, TAIL03);
  {
    lwu(tmp1, Address(a1));
    lwu(tmp2, Address(a2));
    addi(a1, a1, 4);
    addi(a2, a2, 4);
    bne(tmp1, tmp2, DONE);
  }

  bind(TAIL03);
  // 0-3 bytes left.
  test_bit(tmp1, cnt1, 1);
  beqz(tmp1, TAIL01);
  {
    lhu(tmp1, Address(a1));
    lhu(tmp2, Address(a2));
    addi(a1, a1, 2);
    addi(a2, a2, 2);
    bne(tmp1, tmp2, DONE);
  }

  bind(TAIL01);
  // 0-1 bytes left.
  test_bit(tmp1, cnt1, 0);
  beqz(tmp1, SAME);
  {
    lbu(tmp1, Address(a1));
    lbu(tmp2, Address(a2));
    bne(tmp1, tmp2, DONE);
  }

  // Arrays are equal.
  bind(SAME);
  mv(result, true);

  // That's it.
  bind(DONE);
  BLOCK_COMMENT("} string_equals");
}

// jdk.internal.util.ArraysSupport.vectorizedHashCode
void C2_MacroAssembler::arrays_hashcode(Register ary, Register cnt, Register result,
                                        Register tmp1, Register tmp2, Register tmp3,
                                        Register tmp4, Register tmp5, Register tmp6,
                                        BasicType eltype)
{
  assert_different_registers(ary, cnt, result, tmp1, tmp2, tmp3, tmp4, tmp5, tmp6, t0, t1);

  const int elsize = arrays_hashcode_elsize(eltype);
  const int chunks_end_shift = exact_log2(elsize);

  switch (eltype) {
  case T_BOOLEAN: BLOCK_COMMENT("arrays_hashcode(unsigned byte) {"); break;
  case T_CHAR:    BLOCK_COMMENT("arrays_hashcode(char) {");          break;
  case T_BYTE:    BLOCK_COMMENT("arrays_hashcode(byte) {");          break;
  case T_SHORT:   BLOCK_COMMENT("arrays_hashcode(short) {");         break;
  case T_INT:     BLOCK_COMMENT("arrays_hashcode(int) {");           break;
  default:
    ShouldNotReachHere();
  }

  // MIPS (R10000/R12000): MULT issues once every 6 cycles with 5-6 cycles latency (R10000
  // manual, table 1-2): riscv's three multiplies per 4 elements were slower than C2's own
  // loop. Here one multiply per 4 elements (31^^4 * h); the chunk's own part, Horner's rule
  // by shift-and-subtract, runs beside it. (8 per multiply measured the same on biggreen: the
  // shift-and-subtract chain is the limit; 4 leaves less to the one-by-one tail.)
  const int stride = 4;
  const Register pow31_4 = tmp1;
  const Register scratch = tmp2;
  const Register part    = tmp3;
  const Register chunks  = tmp4;
  const Register chunks_end = chunks;

  Label DONE, TAIL, TAIL_LOOP, WIDE_LOOP;

  // result has a value initially

  beqz(cnt, DONE);

  andi(chunks, cnt, ~(stride - 1));
  beqz(chunks, TAIL);

  mv(pow31_4, 923521);           // [31^^4]

  slli(chunks_end, chunks, chunks_end_shift);
  add(chunks_end, ary, chunks_end);
  andi(cnt, cnt, stride - 1);    // don't forget about tail!

  bind(WIDE_LOOP);
  mulw(result, result, pow31_4); // 31^^4 * h
  arrays_hashcode_elload(part, Address(ary, 0 * elsize), eltype);
  for (int i = 1; i < stride; i++) {
    Register e = (i & 1) ? t0 : t1;
    arrays_hashcode_elload(e, Address(ary, i * elsize), eltype);
    slliw(scratch, part, 5);
    subw(part, scratch, part);   // 31 * part
    addw(part, part, e);         //  + e[i]
  }
  addw(result, result, part);    // 31^^4 * h + 31^^3 * e[0] + 31^^2 * e[1] + 31 * e[2] + e[3]
  addi(ary, ary, elsize * stride);
  bne(ary, chunks_end, WIDE_LOOP);
  beqz(cnt, DONE);

  bind(TAIL);
  slli(chunks_end, cnt, chunks_end_shift);
  add(chunks_end, ary, chunks_end);

  bind(TAIL_LOOP);
  arrays_hashcode_elload(t0, Address(ary), eltype);
  slliw(t1, result, 5);         // optimize 31 * result (MIPS: sll)
  subw(result, t1, result);      // with result<<5 - result
  addw(result, result, t0);
  addi(ary, ary, elsize);
  bne(ary, chunks_end, TAIL_LOOP);

  bind(DONE);
  BLOCK_COMMENT("} // arrays_hashcode");
}

int C2_MacroAssembler::arrays_hashcode_elsize(BasicType eltype) {
  switch (eltype) {
  case T_BOOLEAN: return sizeof(jboolean);
  case T_BYTE:    return sizeof(jbyte);
  case T_SHORT:   return sizeof(jshort);
  case T_CHAR:    return sizeof(jchar);
  case T_INT:     return sizeof(jint);
  default:
    ShouldNotReachHere();
    return -1;
  }
}

void C2_MacroAssembler::arrays_hashcode_elload(Register dst, Address src, BasicType eltype) {
  switch (eltype) {
  // T_BOOLEAN used as surrogate for unsigned byte
  case T_BOOLEAN: lbu(dst, src);   break;
  case T_BYTE:     lb(dst, src);   break;
  case T_SHORT:    lh(dst, src);   break;
  case T_CHAR:    lhu(dst, src);   break;
  case T_INT:      lw(dst, src);   break;
  default:
    ShouldNotReachHere();
  }
}

typedef void (Assembler::*conditional_branch_insn)(Register op1, Register op2, Label& label, bool is_far);
typedef void (MacroAssembler::*float_conditional_branch_insn)(FloatRegister op1, FloatRegister op2, Label& label,
                                                              bool is_far, bool is_unordered);

static conditional_branch_insn conditional_branches[] =
{
  /* SHORT branches */
  (conditional_branch_insn)&MacroAssembler::beq,
  (conditional_branch_insn)&MacroAssembler::bgt,
  nullptr, // BoolTest::overflow
  (conditional_branch_insn)&MacroAssembler::blt,
  (conditional_branch_insn)&MacroAssembler::bne,
  (conditional_branch_insn)&MacroAssembler::ble,
  nullptr, // BoolTest::no_overflow
  (conditional_branch_insn)&MacroAssembler::bge,

  /* UNSIGNED branches */
  (conditional_branch_insn)&MacroAssembler::beq,
  (conditional_branch_insn)&MacroAssembler::bgtu,
  nullptr,
  (conditional_branch_insn)&MacroAssembler::bltu,
  (conditional_branch_insn)&MacroAssembler::bne,
  (conditional_branch_insn)&MacroAssembler::bleu,
  nullptr,
  (conditional_branch_insn)&MacroAssembler::bgeu
};

static float_conditional_branch_insn float_conditional_branches[] =
{
  /* FLOAT SHORT branches */
  (float_conditional_branch_insn)&MacroAssembler::float_beq,
  (float_conditional_branch_insn)&MacroAssembler::float_bgt,
  nullptr,  // BoolTest::overflow
  (float_conditional_branch_insn)&MacroAssembler::float_blt,
  (float_conditional_branch_insn)&MacroAssembler::float_bne,
  (float_conditional_branch_insn)&MacroAssembler::float_ble,
  nullptr, // BoolTest::no_overflow
  (float_conditional_branch_insn)&MacroAssembler::float_bge,

  /* DOUBLE SHORT branches */
  (float_conditional_branch_insn)&MacroAssembler::double_beq,
  (float_conditional_branch_insn)&MacroAssembler::double_bgt,
  nullptr,
  (float_conditional_branch_insn)&MacroAssembler::double_blt,
  (float_conditional_branch_insn)&MacroAssembler::double_bne,
  (float_conditional_branch_insn)&MacroAssembler::double_ble,
  nullptr,
  (float_conditional_branch_insn)&MacroAssembler::double_bge
};

void C2_MacroAssembler::cmp_branch(int cmpFlag, Register op1, Register op2, Label& label, bool is_far) {
  assert(cmpFlag >= 0 && cmpFlag < (int)(sizeof(conditional_branches) / sizeof(conditional_branches[0])),
         "invalid conditional branch index");
  (this->*conditional_branches[cmpFlag])(op1, op2, label, is_far);
}

// This is a function should only be used by C2. Flip the unordered when unordered-greater, C2 would use
// unordered-lesser instead of unordered-greater. Finally, commute the result bits at function do_one_bytecode().
void C2_MacroAssembler::float_cmp_branch(int cmpFlag, FloatRegister op1, FloatRegister op2, Label& label, bool is_far) {
  assert(cmpFlag >= 0 && cmpFlag < (int)(sizeof(float_conditional_branches) / sizeof(float_conditional_branches[0])),
         "invalid float conditional branch index");
  int booltest_flag = cmpFlag & ~(C2_MacroAssembler::double_branch_mask);
  (this->*float_conditional_branches[cmpFlag])(op1, op2, label, is_far,
    (booltest_flag == (BoolTest::ge) || booltest_flag == (BoolTest::gt)) ? false : true);
}

void C2_MacroAssembler::enc_cmpUEqNeLeGt_imm0_branch(int cmpFlag, Register op1, Label& L, bool is_far) {
  switch (cmpFlag) {
    case BoolTest::eq:
    case BoolTest::le:
      beqz(op1, L, is_far);
      break;
    case BoolTest::ne:
    case BoolTest::gt:
      bnez(op1, L, is_far);
      break;
    default:
      ShouldNotReachHere();
  }
}

void C2_MacroAssembler::enc_cmpEqNe_imm0_branch(int cmpFlag, Register op1, Label& L, bool is_far) {
  switch (cmpFlag) {
    case BoolTest::eq:
      beqz(op1, L, is_far);
      break;
    case BoolTest::ne:
      bnez(op1, L, is_far);
      break;
    default:
      ShouldNotReachHere();
  }
}

void C2_MacroAssembler::enc_cmove(int cmpFlag, Register op1, Register op2, Register dst, Register src) {
  bool is_unsigned = (cmpFlag & unsigned_branch_mask) == unsigned_branch_mask;
  int op_select = cmpFlag & (~unsigned_branch_mask);

  switch (op_select) {
    case BoolTest::eq:
      cmov_eq(op1, op2, dst, src);
      break;
    case BoolTest::ne:
      cmov_ne(op1, op2, dst, src);
      break;
    case BoolTest::le:
      if (is_unsigned) {
        cmov_leu(op1, op2, dst, src);
      } else {
        cmov_le(op1, op2, dst, src);
      }
      break;
    case BoolTest::ge:
      if (is_unsigned) {
        cmov_geu(op1, op2, dst, src);
      } else {
        cmov_ge(op1, op2, dst, src);
      }
      break;
    case BoolTest::lt:
      if (is_unsigned) {
        cmov_ltu(op1, op2, dst, src);
      } else {
        cmov_lt(op1, op2, dst, src);
      }
      break;
    case BoolTest::gt:
      if (is_unsigned) {
        cmov_gtu(op1, op2, dst, src);
      } else {
        cmov_gt(op1, op2, dst, src);
      }
      break;
    default:
      assert(false, "unsupported compare condition");
      ShouldNotReachHere();
  }
}

void C2_MacroAssembler::enc_cmove_cmp_fp(int cmpFlag, FloatRegister op1, FloatRegister op2, Register dst, Register src, bool is_single) {
  int op_select = cmpFlag & (~unsigned_branch_mask);

  switch (op_select) {
    case BoolTest::eq:
      cmov_cmp_fp_eq(op1, op2, dst, src, is_single);
      break;
    case BoolTest::ne:
      cmov_cmp_fp_ne(op1, op2, dst, src, is_single);
      break;
    case BoolTest::le:
      cmov_cmp_fp_le(op1, op2, dst, src, is_single);
      break;
    case BoolTest::ge:
      cmov_cmp_fp_ge(op1, op2, dst, src, is_single);
      break;
    case BoolTest::lt:
      cmov_cmp_fp_lt(op1, op2, dst, src, is_single);
      break;
    case BoolTest::gt:
      cmov_cmp_fp_gt(op1, op2, dst, src, is_single);
      break;
    default:
      assert(false, "unsupported compare condition");
      ShouldNotReachHere();
  }
}

// Set dst to NaN if any NaN input.
void C2_MacroAssembler::minmax_fp(FloatRegister dst, FloatRegister src1, FloatRegister src2,
                                  FLOAT_TYPE ft, bool is_min) {
  Unimplemented();   // mips's needs porting; Matcher keeps C2 off it
}

// According to Java SE specification, for floating-point round operations, if
// the input is NaN, +/-infinity, or +/-0, the same input is returned as the
// rounded result; this differs from behavior of RISC-V fcvt instructions (which
// round out-of-range values to the nearest max or min value), therefore special
// handling is needed by NaN, +/-Infinity, +/-0.
void C2_MacroAssembler::round_double_mode(FloatRegister dst, FloatRegister src, int round_mode,
                                          Register tmp1, Register tmp2, Register tmp3) {
  Unimplemented();   // mips's needs porting; Matcher keeps C2 off it
}

// According to Java SE specification, for floating-point signum operations, if
// on input we have NaN or +/-0.0 value we should return it,
// otherwise return +/- 1.0 using sign of input.
// one - gives us a floating-point 1.0 (got from matching rule)
// bool is_double - specifies single or double precision operations will be used.
void C2_MacroAssembler::signum_fp(FloatRegister dst, FloatRegister one, bool is_double) {
  Unimplemented();   // mips's needs porting; Matcher keeps C2 off it
}

// j.l.Float.float16ToFloat
void C2_MacroAssembler::float16_to_float(FloatRegister dst, Register src, Register tmp) {
  Unimplemented();   // mips's needs porting; Matcher keeps C2 off it
}

// j.l.Float.floatToFloat16
void C2_MacroAssembler::float_to_float16(Register dst, FloatRegister src, FloatRegister ftmp, Register xtmp) {
  Unimplemented();   // mips's needs porting; Matcher keeps C2 off it
}

// j.l.Float.float16ToFloat

// j.l.Float.float16ToFloat

// j.l.Math.round(float)
//  Returns the closest int to the argument, with ties rounding to positive infinity.
// We need to handle 3 special cases defined by java api spec:
//    NaN,
//    float >= Integer.MAX_VALUE,
//    float <= Integer.MIN_VALUE.

// java.lang.Math.round(double a)
// Returns the closest long to the argument, with ties rounding to positive infinity.

// used by C2 ClearArray patterns.
// base: Address of a buffer to be zeroed
// cnt: Count in HeapWords
//
// base, cnt, v4, v5, v6, v7 and t0 are clobbered.

// Compress char[] array to byte[].
// Intrinsic for java.lang.StringUTF16.compress(char[] src, int srcOff, byte[] dst, int dstOff, int len)
// result: the array length if every element in array can be encoded,
// otherwise, the index of first non-latin1 (> 0xff) character.

// Intrinsic for
//
// - sun/nio/cs/ISO_8859_1$Encoder.implEncodeISOArray
//     return the number of characters copied.
// - java/lang/StringUTF16.compress
//     return index of non-latin1 character if copy fails, otherwise 'len'.
//
// This version always returns the number of characters copied. A successful
// copy will complete with the post-condition: 'res' == 'len', while an
// unsuccessful copy will exit with the post-condition: 0 <= 'res' < 'len'.
//
// Clobbers: src, dst, len, result, t0

// Set dst to NaN if any NaN input.

// Set dst to NaN if any NaN input.
// The destination vector register elements corresponding to masked-off elements
// are handled with a mask-undisturbed policy.

// Set dst to NaN if any NaN input.

bool C2_MacroAssembler::in_scratch_emit_size() {
  if (ciEnv::current()->task() != nullptr) {
    PhaseOutput* phase_output = Compile::current()->output();
    if (phase_output != nullptr && phase_output->in_scratch_emit_size()) {
      return true;
    }
  }
  return MacroAssembler::in_scratch_emit_size();
}

// Set vl and vtype for full and partial vector operations.
// (vma = mu, vta = tu, vill = false)

// In Matcher::scalable_predicate_reg_slots,
// we assume each predicate register is one-eighth of the size of
// scalable vector register, one mask bit per vector byte.

// Vector narrow from src to dst with specified element sizes.
// High part of dst vector will be filled with zero.

// Extract a scalar element from an vector at position 'idx'.
// The input elements in src are expected to be of integral type.

// Extract a scalar element from an vector at position 'idx'.
// The input elements in src are expected to be of floating point type.

