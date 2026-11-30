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

// The native-method signature handlers: M1-1 scaffold, ported in M1-2.

InterpreterRuntime::SignatureHandlerGenerator::SignatureHandlerGenerator(
    const methodHandle& method, CodeBuffer* buffer) : NativeSignatureIterator(method) {
  _masm = new MacroAssembler(buffer);
  _next_slot = 0;
  _stack_offset = 0;
}

void InterpreterRuntime::SignatureHandlerGenerator::pass_int() { Unimplemented(); }
void InterpreterRuntime::SignatureHandlerGenerator::pass_long() { Unimplemented(); }
void InterpreterRuntime::SignatureHandlerGenerator::pass_float() { Unimplemented(); }
void InterpreterRuntime::SignatureHandlerGenerator::pass_double() { Unimplemented(); }
void InterpreterRuntime::SignatureHandlerGenerator::pass_object() { Unimplemented(); }
Register InterpreterRuntime::SignatureHandlerGenerator::next_slot(int* stack_off) { Unimplemented(); return {}; }
void InterpreterRuntime::SignatureHandlerGenerator::generate(uint64_t fingerprint) { Unimplemented(); }
Register InterpreterRuntime::SignatureHandlerGenerator::from() { Unimplemented(); return {}; }
Register InterpreterRuntime::SignatureHandlerGenerator::to() { Unimplemented(); return {}; }
Register InterpreterRuntime::SignatureHandlerGenerator::temp() { Unimplemented(); return {}; }

void SignatureHandlerLibrary::pd_set_handler(address handler) {}

JRT_ENTRY(address,
          InterpreterRuntime::slow_signature_handler(JavaThread* current,
                                                     Method* method,
                                                     intptr_t* from,
                                                     intptr_t* to))
  Unimplemented();
  return nullptr;
JRT_END
