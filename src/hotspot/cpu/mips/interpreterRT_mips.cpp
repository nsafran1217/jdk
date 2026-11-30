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

#include "asm/macroAssembler.inline.hpp"
#include "interpreter/interp_masm.hpp"
#include "interpreter/interpreter.hpp"
#include "interpreter/interpreterRuntime.hpp"
#include "memory/allocation.inline.hpp"
#include "memory/universe.hpp"
#include "oops/method.hpp"
#include "oops/oop.inline.hpp"
#include "runtime/handles.inline.hpp"
#include "runtime/icache.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "runtime/signature.hpp"

#define __ _masm->

// The N64 slot rule is in interpreterRT_mips.hpp.

static const int n_reg_slots = 8;

static Register slot_gpr(int slot)       { return as_Register(c_rarg0->encoding() + slot); }
static FloatRegister slot_fpr(int slot)  { return as_FloatRegister(c_farg0->encoding() + slot); }
static int slot_stack_offset(int slot)   { return (slot - n_reg_slots) * wordSize; }

Register InterpreterRuntime::SignatureHandlerGenerator::from() { return xlocals; }
Register InterpreterRuntime::SignatureHandlerGenerator::to()   { return sp; }
Register InterpreterRuntime::SignatureHandlerGenerator::temp() { return t0; }

InterpreterRuntime::SignatureHandlerGenerator::SignatureHandlerGenerator(
    const methodHandle& method, CodeBuffer* buffer) : NativeSignatureIterator(method) {
  _masm = new MacroAssembler(buffer);
  _next_slot = method->is_static() ? 2 : 1;
}

// An int is in bytes 0-3 of its Java slot: lw reads it sign-extended, as N64 wants.
void InterpreterRuntime::SignatureHandlerGenerator::pass_int() {
  const Address src(from(), Interpreter::local_offset_in_bytes(offset()));
  int slot = next_slot();
  if (slot < n_reg_slots) {
    __ lw(slot_gpr(slot), src);
  } else {
    __ lw(temp(), src);
    __ sd(temp(), Address(to(), slot_stack_offset(slot)));
  }
}

void InterpreterRuntime::SignatureHandlerGenerator::pass_long() {
  const Address src(from(), Interpreter::local_offset_in_bytes(offset() + 1));
  int slot = next_slot();
  if (slot < n_reg_slots) {
    __ ld(slot_gpr(slot), src);
  } else {
    __ ld(temp(), src);
    __ sd(temp(), Address(to(), slot_stack_offset(slot)));
  }
}

void InterpreterRuntime::SignatureHandlerGenerator::pass_float() {
  const Address src(from(), Interpreter::local_offset_in_bytes(offset()));
  int slot = next_slot();
  if (slot < n_reg_slots) {
    __ flw(slot_fpr(slot), src);
  } else {
    __ lw(temp(), src);
    __ sw(temp(), Address(to(), slot_stack_offset(slot)));
  }
}

void InterpreterRuntime::SignatureHandlerGenerator::pass_double() {
  const Address src(from(), Interpreter::local_offset_in_bytes(offset() + 1));
  int slot = next_slot();
  if (slot < n_reg_slots) {
    __ fld(slot_fpr(slot), src);
  } else {
    __ ld(temp(), src);
    __ sd(temp(), Address(to(), slot_stack_offset(slot)));
  }
}

// A handle: the address of the Java slot, or null for a null reference.
void InterpreterRuntime::SignatureHandlerGenerator::pass_object() {
  int slot = next_slot();
  if (slot == 1) {
    assert(offset() == 0, "slot 1 can only be the (non-null) receiver");
    __ add(c_rarg1, from(), Interpreter::local_offset_in_bytes(offset()));
    return;
  }
  __ add(t1, from(), Interpreter::local_offset_in_bytes(offset()));
  __ ld(temp(), Address(t1, 0));
  __ movz(t1, zr, temp());
  if (slot < n_reg_slots) {
    __ mv(slot_gpr(slot), t1);
  } else {
    __ sd(t1, Address(to(), slot_stack_offset(slot)));
  }
}

void InterpreterRuntime::SignatureHandlerGenerator::generate(uint64_t fingerprint) {
  // generate code to handle arguments
  iterate(fingerprint);

  // return result handler
  __ li48(v0, (int64_t)(uintptr_t)Interpreter::result_handler(method()->result_type()));
  __ ret();

  __ flush();
}


// Implementation of SignatureHandlerLibrary

void SignatureHandlerLibrary::pd_set_handler(address handler) {}


// The slow handler (generate_slow_signature_handler) gives this the outgoing stack argument
// area `to`; the eight register slots are the words just below it, which the stub then
// loads into both $a<i> and $f<12+i>.
class SlowSignatureHandler : public NativeSignatureIterator {
 private:
  address   _from;
  intptr_t* _to;
  intptr_t* _regs;
  int       _slot;

  intptr_t* single_slot_addr() {
    intptr_t* from_addr = (intptr_t*)(_from + Interpreter::local_offset_in_bytes(0));
    _from -= Interpreter::stackElementSize;
    return from_addr;
  }

  intptr_t* double_slot_addr() {
    intptr_t* from_addr = (intptr_t*)(_from + Interpreter::local_offset_in_bytes(1));
    _from -= 2 * Interpreter::stackElementSize;
    return from_addr;
  }

  void put(intptr_t value) {
    if (_slot < n_reg_slots) {
      _regs[_slot] = value;
    } else {
      _to[_slot - n_reg_slots] = value;
    }
    _slot++;
  }

  virtual void pass_int()    { put((intptr_t)*(jint*)single_slot_addr()); }
  virtual void pass_long()   { put(*double_slot_addr()); }
  virtual void pass_double() { put(*double_slot_addr()); }

  virtual void pass_object() {
    intptr_t* addr = single_slot_addr();
    put(*addr == 0 ? (intptr_t)0 : (intptr_t)addr);
  }

  // In a register slot the float is the low half (ldc1 loads it into the FPR's low half);
  // on the stack it is in bytes 0-3.
  virtual void pass_float() {
    juint bits = *(juint*)single_slot_addr();
    if (_slot < n_reg_slots) {
      _regs[_slot] = (intptr_t)bits;
    } else {
      *(juint*)&_to[_slot - n_reg_slots] = bits;
    }
    _slot++;
  }

 public:
  SlowSignatureHandler(const methodHandle& method, address from, intptr_t* to)
    : NativeSignatureIterator(method) {
    _from = from;
    _to   = to;
    _regs = to - n_reg_slots;
    _slot = method->is_static() ? 2 : 1;
  }
};


JRT_ENTRY(address,
          InterpreterRuntime::slow_signature_handler(JavaThread* current,
                                                     Method* method,
                                                     intptr_t* from,
                                                     intptr_t* to))
  methodHandle m(current, (Method*)method);
  assert(m->is_native(), "sanity check");

  // handle arguments
  SlowSignatureHandler ssh(m, (address)from, to);
  ssh.iterate(UCONST64(-1));

  // return result handler
  return Interpreter::result_handler(m->result_type());
JRT_END
