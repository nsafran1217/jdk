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

#ifndef CPU_MIPS_INTERPRETERRT_MIPS_HPP
#define CPU_MIPS_INTERPRETERRT_MIPS_HPP

// This is included in the middle of class Interpreter.
// Do not include files here.

// Native method calls.
//
// The handler copies a native method's Java arguments into the N64 C argument slots
// (checked against GCC 15.2's code, tools/gate/FINDINGS.md "N64 calls"): argument i of the
// C call occupies slot i whatever its type; slots 0-7 are $a<i> for an integer or pointer
// and $f<12+i> for a float or double; slot 8 on is the stack, sp + 8*(i-8). Integers are
// sign-extended to 64 bits. A float is in the low half of its FPR; in a stack slot it is in
// bytes 0-3 (padded upward).
//
// Slot 0 is the JNIEnv*; for a static method slot 1 is the class mirror; both are loaded
// by the native entry after the handler runs.

class SignatureHandlerGenerator: public NativeSignatureIterator {
 private:
  MacroAssembler* _masm;
  int _next_slot;               // next N64 argument slot: 0-7 in registers, then the stack

  void pass_int();
  void pass_long();
  void pass_float();
  void pass_double();
  void pass_object();

  // Claims the next argument slot.
  int next_slot() { return _next_slot++; }

 public:
  // Creation
  SignatureHandlerGenerator(const methodHandle& method, CodeBuffer* buffer);

  // Code generation
  void generate(uint64_t fingerprint);

  // Code generation support
  static Register from();
  static Register to();
  static Register temp();
};

#endif // CPU_MIPS_INTERPRETERRT_MIPS_HPP
