/*
 * Copyright (c) 1998, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2014, Red Hat Inc. All rights reserved.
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

#include "asm/macroAssembler.hpp"
#include "code/relocInfo.hpp"
#include "nativeInst_mips.hpp"
#include "oops/oop.inline.hpp"
#include "runtime/safepoint.hpp"

// Addresses in code are li48 sequences (NativeMovConstReg), on their own (oops, metadata,
// internal and external words) or heading a runtime call (li48 $t9; jalr) or NativeJump
// (li48 $at; jr), except a patchable Java call (NativeCall), whose target is a data word. A
// relocation points at the sequence's first instruction. The values are absolute, so code
// that moves keeps its calls; internal words are rewritten.

void Relocation::pd_set_data_value(address x, bool verify_only) {
  NativeInstruction* ni = nativeInstruction_at(addr());
  assert(ni->is_li48(), "li48 expected at a data relocation");
  if (verify_only) {
    guarantee(ni->li48_value(0) == (int64_t)(uintptr_t)x, "data relocation mismatch");
    return;
  }
  ni->set_li48_value(0, (int64_t)(uintptr_t)x);
}

address Relocation::pd_call_destination(address orig_addr) {
  assert(is_call(), "should be a call here");
  NativeInstruction* ni = nativeInstruction_at(addr());
  if (ni->is_call()) {
    return nativeCall_at(addr())->destination();
  }
  if (NativeLi48Call::is_at(addr())) {
    return ((NativeLi48Call*)addr())->destination();
  }
  assert(ni->is_jump(), "call or jump expected at a call relocation");
  return nativeJump_at(addr())->jump_destination();
}

void Relocation::pd_set_call_destination(address x) {
  assert(is_call(), "should be a call here");
  NativeInstruction* ni = nativeInstruction_at(addr());
  if (ni->is_call()) {
    nativeCall_at(addr())->set_destination(x);
  } else if (NativeLi48Call::is_at(addr())) {
    ((NativeLi48Call*)addr())->set_destination(x);
  } else {
    assert(ni->is_jump(), "call or jump expected at a call relocation");
    nativeJump_at(addr())->set_jump_destination(x);
  }
}

// No address is stored as data in the code stream (no literal pools).
address* Relocation::pd_address_in_code() {
  ShouldNotReachHere();
  return nullptr;
}

address Relocation::pd_get_address_from_code() {
  NativeInstruction* ni = nativeInstruction_at(addr());
  assert(ni->is_li48(), "li48 expected");
  return (address)(intptr_t)ni->li48_value(0);
}

void poll_Relocation::fix_relocation_after_move(const CodeBuffer* src, CodeBuffer* dest) {
  // The poll reads the thread's polling word: nothing in it depends on the code's address.
}

void metadata_Relocation::pd_fix_value(address x) {
}
