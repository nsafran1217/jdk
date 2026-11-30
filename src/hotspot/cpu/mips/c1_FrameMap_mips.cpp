/*
 * Copyright (c) 1999, 2025, Oracle and/or its affiliates. All rights reserved.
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

#include "c1/c1_FrameMap.hpp"
#include "c1/c1_LIR.hpp"
#include "runtime/sharedRuntime.hpp"
#include "vmreg_mips.inline.hpp"

LIR_Opr FrameMap::map_to_opr(BasicType type, VMRegPair* reg, bool) {
  LIR_Opr opr = LIR_OprFact::illegalOpr;
  VMReg r_1 = reg->first();
  VMReg r_2 = reg->second();
  if (r_1->is_stack()) {
    // Convert stack slot to an SP offset
    // The calling convention does not count the SharedRuntime::out_preserve_stack_slots() value
    // so we must add it in here.
    int st_off = (r_1->reg2stack() + SharedRuntime::out_preserve_stack_slots()) * VMRegImpl::stack_slot_size;
    opr = LIR_OprFact::address(new LIR_Address(sp_opr, st_off, type));
  } else if (r_1->is_Register()) {
    Register reg1 = r_1->as_Register();
    if (r_2->is_Register() && (type == T_LONG || type == T_DOUBLE)) {
      Register reg2 = r_2->as_Register();
      assert(reg2 == reg1, "must be same register");
      opr = as_long_opr(reg1);
    } else if (is_reference_type(type)) {
      opr = as_oop_opr(reg1);
    } else if (type == T_METADATA) {
      opr = as_metadata_opr(reg1);
    } else if (type == T_ADDRESS) {
      opr = as_address_opr(reg1);
    } else {
      opr = as_opr(reg1);
    }
  } else if (r_1->is_FloatRegister()) {
    assert(type == T_DOUBLE || type == T_FLOAT, "wrong type");
    int num = r_1->as_FloatRegister()->encoding();
    if (type == T_FLOAT) {
      opr = LIR_OprFact::single_fpu(num);
    } else {
      opr = LIR_OprFact::double_fpu(num);
    }
  } else {
    ShouldNotReachHere();
  }
  return opr;
}

LIR_Opr FrameMap::zr_opr;
LIR_Opr FrameMap::r1_opr;
LIR_Opr FrameMap::r2_opr;
LIR_Opr FrameMap::r3_opr;
LIR_Opr FrameMap::r4_opr;
LIR_Opr FrameMap::r5_opr;
LIR_Opr FrameMap::r6_opr;
LIR_Opr FrameMap::r7_opr;
LIR_Opr FrameMap::r8_opr;
LIR_Opr FrameMap::r9_opr;
LIR_Opr FrameMap::r10_opr;
LIR_Opr FrameMap::r11_opr;
LIR_Opr FrameMap::r12_opr;
LIR_Opr FrameMap::r13_opr;
LIR_Opr FrameMap::r14_opr;
LIR_Opr FrameMap::r15_opr;
LIR_Opr FrameMap::r16_opr;
LIR_Opr FrameMap::r17_opr;
LIR_Opr FrameMap::r18_opr;
LIR_Opr FrameMap::r19_opr;
LIR_Opr FrameMap::r20_opr;
LIR_Opr FrameMap::r21_opr;
LIR_Opr FrameMap::r22_opr;
LIR_Opr FrameMap::r23_opr;
LIR_Opr FrameMap::r24_opr;
LIR_Opr FrameMap::r25_opr;
LIR_Opr FrameMap::r26_opr;
LIR_Opr FrameMap::r27_opr;
LIR_Opr FrameMap::r28_opr;
LIR_Opr FrameMap::r29_opr;
LIR_Opr FrameMap::r30_opr;
LIR_Opr FrameMap::r31_opr;

LIR_Opr FrameMap::fp_opr;
LIR_Opr FrameMap::sp_opr;

LIR_Opr FrameMap::receiver_opr;

LIR_Opr FrameMap::zr_oop_opr;
LIR_Opr FrameMap::r1_oop_opr;
LIR_Opr FrameMap::r2_oop_opr;
LIR_Opr FrameMap::r3_oop_opr;
LIR_Opr FrameMap::r4_oop_opr;
LIR_Opr FrameMap::r5_oop_opr;
LIR_Opr FrameMap::r6_oop_opr;
LIR_Opr FrameMap::r7_oop_opr;
LIR_Opr FrameMap::r8_oop_opr;
LIR_Opr FrameMap::r9_oop_opr;
LIR_Opr FrameMap::r10_oop_opr;
LIR_Opr FrameMap::r11_oop_opr;
LIR_Opr FrameMap::r12_oop_opr;
LIR_Opr FrameMap::r13_oop_opr;
LIR_Opr FrameMap::r14_oop_opr;
LIR_Opr FrameMap::r15_oop_opr;
LIR_Opr FrameMap::r16_oop_opr;
LIR_Opr FrameMap::r17_oop_opr;
LIR_Opr FrameMap::r18_oop_opr;
LIR_Opr FrameMap::r19_oop_opr;
LIR_Opr FrameMap::r20_oop_opr;
LIR_Opr FrameMap::r21_oop_opr;
LIR_Opr FrameMap::r22_oop_opr;
LIR_Opr FrameMap::r23_oop_opr;
LIR_Opr FrameMap::r24_oop_opr;
LIR_Opr FrameMap::r25_oop_opr;
LIR_Opr FrameMap::r26_oop_opr;
LIR_Opr FrameMap::r27_oop_opr;
LIR_Opr FrameMap::r28_oop_opr;
LIR_Opr FrameMap::r29_oop_opr;
LIR_Opr FrameMap::r30_oop_opr;
LIR_Opr FrameMap::r31_oop_opr;

LIR_Opr FrameMap::t0_opr;
LIR_Opr FrameMap::t1_opr;
LIR_Opr FrameMap::t0_long_opr;
LIR_Opr FrameMap::t1_long_opr;

LIR_Opr FrameMap::r10_metadata_opr;
LIR_Opr FrameMap::r11_metadata_opr;
LIR_Opr FrameMap::r12_metadata_opr;
LIR_Opr FrameMap::r13_metadata_opr;
LIR_Opr FrameMap::r14_metadata_opr;
LIR_Opr FrameMap::r15_metadata_opr;

LIR_Opr FrameMap::long10_opr;
LIR_Opr FrameMap::long11_opr;
LIR_Opr FrameMap::fpu0_float_opr;
LIR_Opr FrameMap::fpu0_double_opr;

LIR_Opr FrameMap::_caller_save_cpu_regs[] = {};
LIR_Opr FrameMap::_caller_save_fpu_regs[] = {};

//--------------------------------------------------------
//               FrameMap
//--------------------------------------------------------
// |---f31--|
// |---..---|
// |---f28--|
// |---f27--|<---pd_last_callee_saved_fpu_reg_2
// |---..---|
// |---f18--|<---pd_first_callee_saved_fpu_reg_2
// |---f17--|
// |---..---|
// |---f10--|
// |---f9---|<---pd_last_callee_saved_fpu_reg_1
// |---f8---|<---pd_first_callee_saved_fpu_reg_1
// |---f7---|
// |---..---|
// |---f0---|
// |---xheapbase--|
// |---xthread--|
// |---fp---|
// |---x4---|
// |---gp---|
// |---sp---|
// |---ra---|
// |---zr---|
// |---x26--|<---pd_last_callee_saved_reg
// |---..---|
// |---r18--|
// |---r17---|<---pd_first_callee_saved_reg
// |---t8--|
// |---..---|
// |---a0--|
// |---a7--|
// |---..---|
// |---v0--|
// |---t2---|

void FrameMap::initialize() {
  assert(!_init_done, "once");

  int i = 0;

  // MIPS (c1_Defs_mips.hpp): the names keep mips's numbers, bound to MIPS registers by role
  // (mips v0, the result, is $v0; a1-a7 are $a1-$a7; a0 is $a0).
  // caller save register
  map_register(i, t2); r7_opr  = LIR_OprFact::single_cpu(i); i++;
  map_register(i, v0); r10_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a1); r11_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a2); r12_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a3); r13_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a4); r14_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a5); r15_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a6); r16_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a7); r17_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, a0); r28_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, v1); r29_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, t3); r30_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, t8); r31_opr = LIR_OprFact::single_cpu(i); i++;

  // callee save register ($s1-$s5, $s7: the interpreter's, free in compiled code)
  map_register(i, r17); r9_opr  = LIR_OprFact::single_cpu(i); i++;
  map_register(i, r18); r18_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, r19); r19_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, r20); r20_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, r21); r21_opr = LIR_OprFact::single_cpu(i); i++;
  map_register(i, r23); r22_opr = LIR_OprFact::single_cpu(i); i++;
  r24_opr = r25_opr = r26_opr = LIR_OprFact::illegalOpr;   // mips has three more

  // special register
  map_register(i, zr);  zr_opr  = LIR_OprFact::single_cpu(i); i++;  // zr
  map_register(i, ra);  r1_opr  = LIR_OprFact::single_cpu(i); i++;  // ra
  map_register(i, sp);  r2_opr  = LIR_OprFact::single_cpu(i); i++;  // sp
  map_register(i, gp);  r3_opr  = LIR_OprFact::single_cpu(i); i++;  // gp
  map_register(i, k0);  r4_opr  = LIR_OprFact::single_cpu(i); i++;  // k0 (kernel)
  map_register(i, fp);  r8_opr  = LIR_OprFact::single_cpu(i); i++;  // fp
  map_register(i, xthread);   r23_opr = LIR_OprFact::single_cpu(i); i++;  // java thread
  map_register(i, xheapbase); r27_opr = LIR_OprFact::single_cpu(i); i++;  // heapbase
  map_register(i, k1);  i++;                                          // k1 (kernel)
  map_register(i, rscratch); i++;                                     // $at, MacroAssembler scratch
  map_register(i, rcall); i++;                                        // $t9, C call target

  // tmp register
  map_register(i, t0);  r5_opr  = LIR_OprFact::single_cpu(i); i++;  // t0
  map_register(i, t1);  r6_opr  = LIR_OprFact::single_cpu(i); i++;  // t1

  t0_opr = r5_opr;
  t1_opr = r6_opr;
  t0_long_opr = LIR_OprFact::double_cpu(r5_opr->cpu_regnr(), r5_opr->cpu_regnr());
  t1_long_opr = LIR_OprFact::double_cpu(r6_opr->cpu_regnr(), r6_opr->cpu_regnr());

  long10_opr  = LIR_OprFact::double_cpu(r10_opr->cpu_regnr(), r10_opr->cpu_regnr());
  long11_opr  = LIR_OprFact::double_cpu(r11_opr->cpu_regnr(), r11_opr->cpu_regnr());

  fpu0_float_opr   = LIR_OprFact::single_fpu(0);   // $f0, the FP result
  fpu0_double_opr  = LIR_OprFact::double_fpu(0);

  i = 0;
  _caller_save_cpu_regs[i++]  = r7_opr;
  _caller_save_cpu_regs[i++]  = r10_opr;
  _caller_save_cpu_regs[i++]  = r11_opr;
  _caller_save_cpu_regs[i++]  = r12_opr;
  _caller_save_cpu_regs[i++]  = r13_opr;
  _caller_save_cpu_regs[i++]  = r14_opr;
  _caller_save_cpu_regs[i++]  = r15_opr;
  _caller_save_cpu_regs[i++]  = r16_opr;
  _caller_save_cpu_regs[i++]  = r17_opr;
  _caller_save_cpu_regs[i++]  = r28_opr;
  _caller_save_cpu_regs[i++]  = r29_opr;
  _caller_save_cpu_regs[i++]  = r30_opr;
  _caller_save_cpu_regs[i++]  = r31_opr;

  _init_done = true;

  zr_oop_opr  = as_oop_opr(zr);
  r1_oop_opr  = as_oop_opr(ra);
  r2_oop_opr  = as_oop_opr(sp);
  r3_oop_opr  = as_oop_opr(gp);
  r4_oop_opr  = as_oop_opr(k0);
  r5_oop_opr  = as_oop_opr(t0);
  r6_oop_opr  = as_oop_opr(t1);
  r7_oop_opr  = as_oop_opr(t2);
  r8_oop_opr  = as_oop_opr(fp);
  r9_oop_opr  = as_oop_opr(r17);
  r10_oop_opr = as_oop_opr(v0);
  r11_oop_opr = as_oop_opr(a1);
  r12_oop_opr = as_oop_opr(a2);
  r13_oop_opr = as_oop_opr(a3);
  r14_oop_opr = as_oop_opr(a4);
  r15_oop_opr = as_oop_opr(a5);
  r16_oop_opr = as_oop_opr(a6);
  r17_oop_opr = as_oop_opr(a7);
  r18_oop_opr = as_oop_opr(r18);
  r19_oop_opr = as_oop_opr(r19);
  r20_oop_opr = as_oop_opr(r20);
  r21_oop_opr = as_oop_opr(r21);
  r22_oop_opr = as_oop_opr(r23);
  r23_oop_opr = as_oop_opr(xthread);
  r24_oop_opr = LIR_OprFact::illegalOpr;
  r25_oop_opr = LIR_OprFact::illegalOpr;
  r26_oop_opr = LIR_OprFact::illegalOpr;
  r27_oop_opr = as_oop_opr(xheapbase);
  r28_oop_opr = as_oop_opr(a0);
  r29_oop_opr = as_oop_opr(v1);
  r30_oop_opr = as_oop_opr(t3);
  r31_oop_opr = as_oop_opr(t8);

  r10_metadata_opr = as_metadata_opr(v0);
  r11_metadata_opr = as_metadata_opr(a1);
  r12_metadata_opr = as_metadata_opr(a2);
  r13_metadata_opr = as_metadata_opr(a3);
  r14_metadata_opr = as_metadata_opr(a4);
  r15_metadata_opr = as_metadata_opr(a5);

  sp_opr = as_pointer_opr(sp);
  fp_opr = as_pointer_opr(fp);

  VMRegPair regs;
  BasicType sig_bt = T_OBJECT;
  SharedRuntime::java_calling_convention(&sig_bt, &regs, 1);
  receiver_opr = as_oop_opr(regs.first()->as_Register());

  for (i = 0; i < nof_caller_save_fpu_regs; i++) {
    _caller_save_fpu_regs[i] = LIR_OprFact::single_fpu(i);
  }
}


Address FrameMap::make_new_address(ByteSize sp_offset) const {
  return Address(sp, in_bytes(sp_offset));
}


// ----------------mapping-----------------------
// all mapping is based on fp addressing, except for simple leaf methods where we access
// the locals sp based (and no frame is built)


// Frame for simple leaf methods (quick entries)
//
//   +----------+
//   | ret addr |   <- TOS
//   +----------+
//   | args     |
//   | ......   |

// Frame for standard methods
//
//   | .........|  <- TOS
//   | locals   |
//   +----------+
//   |  old fp, |
//   +----------+
//   | ret addr |
//   +----------+
//   |  args    |  <- FP
//   | .........|


// For OopMaps, map a local variable or spill index to an VMRegImpl name.
// This is the offset from sp() in the frame of the slot for the index,
// skewed by VMRegImpl::stack0 to indicate a stack location (vs.a register.)
//
//           framesize +
//           stack0         stack0          0  <- VMReg
//             |              | <registers> |
//  ...........|..............|.............|
//      0 1 2 3 x x 4 5 6 ... |                <- local indices
//      ^           ^        sp()                 ( x x indicate link
//      |           |                               and return addr)
//  arguments   non-argument locals


VMReg FrameMap::fpu_regname (int n) {
  // Return the OptoReg name for the fpu stack slot "n"
  // A spilled fpu stack slot comprises to two single-word OptoReg's.
  return as_FloatRegister(n)->as_VMReg();
}

LIR_Opr FrameMap::stack_pointer() {
  return FrameMap::sp_opr;
}

// JSR 292
LIR_Opr FrameMap::method_handle_invoke_SP_save_opr() {
  return LIR_OprFact::illegalOpr;  // Not needed on mips
}

bool FrameMap::validate_frame() {
  return true;
}
