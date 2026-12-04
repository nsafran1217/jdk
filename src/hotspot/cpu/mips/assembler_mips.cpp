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
#include "interpreter/interpreter.hpp"
#include "memory/resourceArea.hpp"
#include "runtime/sharedRuntime.hpp"
#include "ci/ciEnv.hpp"
#include "compiler/compilerThread.hpp"
#include "compiler/compileTask.hpp"
#include "runtime/atomic.hpp"

// Far branches on demand. A compile whose branch can't reach (+-128KB) fails; its method goes
// into this set, and the next compile of it (when it is hot again) emits the MacroAssembler's
// is_far branches as a near branch to a far jump (MacroAssembler::far_branch). Only methods
// past 128KB of code pay for that, and C2 still shortens every branch that reaches. A failure
// in a far-branch compile marks the method not compilable at that tier (as before).
// Stale entries (a method unloaded, its Method* reused) only cost the new method far branches.
static const int far_methods_max = 64;
static Method* volatile far_methods[far_methods_max];
static volatile int far_methods_count = 0;

static Method* compiling_method() {
  Thread* t = Thread::current_or_null();
  if (t == nullptr || !t->is_Compiler_thread()) return nullptr;
  ciEnv* env = CompilerThread::cast(t)->env();
  if (env == nullptr || env->task() == nullptr) return nullptr;
  return env->task()->method();
}

static bool is_far_method(Method* m) {
  int n = Atomic::load_acquire(&far_methods_count);
  for (int i = 0; i < n && i < far_methods_max; i++) {
    if (Atomic::load(&far_methods[i]) == m) return true;
  }
  return false;
}

bool Assembler::use_far_branches() {
  Method* m = compiling_method();
  return m != nullptr && is_far_method(m);
}

bool Assembler::abandon_compile_for_far_branch() {
  Thread* t = Thread::current_or_null();
  if (t == nullptr || !t->is_Compiler_thread()) return false;
  ciEnv* env = CompilerThread::cast(t)->env();
  if (env == nullptr) return false;
  if (env->failing()) return true;               // reported once per compile
  Method* m = compiling_method();
  if (m != nullptr && !is_far_method(m)) {
    int i = Atomic::fetch_then_add(&far_methods_count, 1);
    if (i < far_methods_max) {
      Atomic::store(&far_methods[i], m);
      env->record_failure("MIPS branch out of range: retry with far branches");
      return true;
    }
  }
  env->record_method_not_compilable("MIPS branch out of range (even with far branches)");
  return true;
}

// The target of the branch or jump at 'branch'.
address Assembler::branch_target(address branch) {
  mips::insn_t* p = (mips::insn_t*)branch;
  mips::insn_t insn = *p;
  if ((insn >> 26) == mips::op_lui) {
    int64_t hi = (int16_t)(p[0] & 0xffff);
    return (address)((hi << 32) | (int64_t)(p[1] & 0xffff) << 16 | (int64_t)(p[3] & 0xffff));
  }
  if (mips::IsJType(insn)) {
    uintptr_t region = (uintptr_t)(branch + instruction_size) & ~(uintptr_t)0x0fffffff;
    return (address)(region | (uintptr_t)(insn & 0x3ffffff) << 2);
  }
  return branch + instruction_size + (int64_t)mips::BranchOffset(insn) * instruction_size;
}

void Assembler::patch_branch(address branch, address target) {
  mips::insn_t* p = (mips::insn_t*)branch;
  mips::insn_t insn = *p;
  if ((insn >> 26) == mips::op_lui) {
    // An li48 materializing a label's address (MacroAssembler::set_last_Java_frame).
    int64_t v = (int64_t)(uintptr_t)target;
    p[0] = (p[0] & 0xffff0000u) | (mips::insn_t)((v >> 32) & 0xffff);
    p[1] = (p[1] & 0xffff0000u) | (mips::insn_t)((v >> 16) & 0xffff);
    p[3] = (p[3] & 0xffff0000u) | (mips::insn_t)(v & 0xffff);
    return;
  }
  if (mips::IsJType(insn)) {
    guarantee((((uintptr_t)(branch + instruction_size)) & ~(uintptr_t)0x0fffffff) ==
              (((uintptr_t)target) & ~(uintptr_t)0x0fffffff), "j/jal target outside the 256 MB region");
    *p = (insn & 0xfc000000u) | (mips::insn_t)(((uintptr_t)target >> 2) & 0x3ffffff);
  } else {
    int64_t delta = (int64_t)(target - (branch + instruction_size));
    guarantee((delta & 3) == 0, "branch target misaligned");
    if (!is_simm16(delta >> 2)) {
      guarantee(abandon_compile_for_far_branch(), "branch target out of range");
      delta = 0;
    }
    *p = mips::PatchBranchOffset(insn, (int32_t)(delta >> 2));
  }
}

void Assembler::pd_patch_instruction(address branch, address target, const char* file, int line) {
  patch_branch(branch, target);
}

// Code padding: an all-zero word is a MIPS nop.
static RelocationHolder mips_address_relocation(address target, relocInfo::relocType rtype) {
  switch (rtype) {
    case relocInfo::external_word_type: return external_word_Relocation::spec(target);
    case relocInfo::internal_word_type: return internal_word_Relocation::spec(target);
    case relocInfo::opt_virtual_call_type: return opt_virtual_call_Relocation::spec();
    case relocInfo::static_call_type: return static_call_Relocation::spec();
    case relocInfo::runtime_call_type: return runtime_call_Relocation::spec();
    case relocInfo::poll_type:
    case relocInfo::poll_return_type: return Relocation::spec_simple(rtype);
    case relocInfo::none: return RelocationHolder::none;
    default: ShouldNotReachHere(); return RelocationHolder::none;
  }
}

Address::Address(address target, relocInfo::relocType rtype)
  : _base(noreg), _offset(0), _mode(literal), _rspec(mips_address_relocation(target, rtype)), _target(target) {}

int AbstractAssembler::code_fill_byte() {
  return 0;
}
