/*
 * Copyright (c) 2003, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright 2007, 2008, 2009, 2010 Red Hat, Inc.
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

#include "asm/assembler.inline.hpp"
#include "asm/macroAssembler.hpp"
#include "atomic_irix_mips.hpp"
#include "code/codeCache.hpp"
#include "code/nativeInst.hpp"
#include "classfile/vmSymbols.hpp"
#include "code/vtableStubs.hpp"
#include "interpreter/interpreter.hpp"
#include "jvm.h"
#include "memory/allocation.inline.hpp"
#include "os_irix.hpp"
#include "os_posix.hpp"
#include "prims/jniFastGetField.hpp"
#include "prims/jvm_misc.hpp"
#include "runtime/arguments.hpp"
#include "runtime/frame.inline.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "runtime/java.hpp"
#include "runtime/javaCalls.hpp"
#include "runtime/javaThread.hpp"
#include "runtime/mutexLocker.hpp"
#include "runtime/osThread.hpp"
#include "runtime/safepointMechanism.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubRoutines.hpp"
#include "runtime/timer.hpp"
#include "signals_posix.hpp"
#include "logging/log.hpp"
#include "utilities/align.hpp"
#include "utilities/events.hpp"
#include "utilities/vmError.hpp"

#include <sys/resource.h>

address os::current_stack_pointer() {
  // return the address of the current function
  return (address)__builtin_frame_address(0);
}

frame os::get_sender_for_C_frame(frame* fr) {
  ShouldNotCallThis();
  return frame(nullptr, nullptr); // silence compile warning.
}

frame os::current_frame() {
  // The only thing that calls this is the stack printing code in
  // VMError::report:
  //   - Step 110 (printing stack bounds) uses the sp in the frame
  //     to determine the amount of free space on the stack.  We
  //     set the sp to a close approximation of the real value in
  //     order to allow this step to complete.
  //   - Step 120 (printing native stack) tries to walk the stack.
  //     The frame we create has a null pc, which is ignored as an
  //     invalid frame.
  frame dummy = frame();
  dummy.set_sp((intptr_t *) current_stack_pointer());
  return dummy;
}

char* os::non_memory_address_word() {
  // Must never look like an address returned by reserve_memory,
  // even in its subfields (as defined by the CPU immediate fields,
  // if the CPU splits constants across multiple instructions).
  // This is the value for x86; works pretty well for PPC too.
  return (char *) -1;
}

address os::Posix::ucontext_get_pc(const ucontext_t* uc) {
  // IRIX N64: uc_mcontext.gregs[CTX_EPC] (tools/gate/sigprobe.c).
  return (address)uc->uc_mcontext.gregs[CTX_EPC];
}

void os::Posix::ucontext_set_pc(ucontext_t* uc, address pc) {
  uc->uc_mcontext.gregs[CTX_EPC] = (greg_t)pc;
}

intptr_t* os::Irix::ucontext_get_sp(const ucontext_t* uc) {
  return (intptr_t*)uc->uc_mcontext.gregs[CTX_SP];
}

intptr_t* os::Irix::ucontext_get_fp(const ucontext_t* uc) {
  // $s8 is the frame pointer (GCC -fno-omit-frame-pointer).
  return (intptr_t*)uc->uc_mcontext.gregs[CTX_S8];
}

address os::fetch_frame_from_context(const void* ucVoid,
                                     intptr_t** ret_sp,
                                     intptr_t** ret_fp) {
  address epc;
  const ucontext_t* uc = (const ucontext_t*)ucVoid;

  if (uc != nullptr) {
    epc = os::Posix::ucontext_get_pc(uc);
    if (ret_sp) {
      *ret_sp = (intptr_t*) os::Irix::ucontext_get_sp(uc);
    }
    if (ret_fp) {
      *ret_fp = (intptr_t*) os::Irix::ucontext_get_fp(uc);
    }
  } else {
    epc = nullptr;
    if (ret_sp) {
      *ret_sp = nullptr;
    }
    if (ret_fp) {
      *ret_fp = nullptr;
    }
  }

  return epc;
}

frame os::fetch_compiled_frame_from_context(const void* ucVoid) {
  const ucontext_t* uc = (const ucontext_t*)ucVoid;
  // In compiled code, the stack banging is performed before RA has been saved in the
  // frame. RA is live, and SP and FP belong to the caller. A call returns 8 bytes past
  // the jalr (its delay slot), so step back into the calling instruction.
  intptr_t* frame_fp = os::Irix::ucontext_get_fp(uc);
  intptr_t* frame_sp = os::Irix::ucontext_get_sp(uc);
  address frame_pc = (address)(uc->uc_mcontext.gregs[CTX_RA] - 2 * NativeInstruction::instruction_size);
  return frame(frame_sp, frame_fp, frame_pc);
}

frame os::fetch_frame_from_context(const void* ucVoid) {
  intptr_t* frame_sp = nullptr;
  intptr_t* frame_fp = nullptr;
  address epc = fetch_frame_from_context(ucVoid, &frame_sp, &frame_fp);
  if (!is_readable_pointer(epc)) {
    // Try to recover from calling into bad memory: assume the new frame has not been
    // set up, as for a compiled frame's stack bang.
    return fetch_compiled_frame_from_context(ucVoid);
  }
  return frame(frame_sp, frame_fp, epc);
}

intptr_t* os::fetch_bcp_from_context(const void* ucVoid) {
  assert(ucVoid != nullptr, "invariant");
  const ucontext_t* uc = (const ucontext_t*)ucVoid;
  assert(os::Posix::ucontext_is_interpreter(uc), "invariant");
  return reinterpret_cast<intptr_t*>(uc->uc_mcontext.gregs[CTX_R0 + xbcp->encoding()]);
}

bool PosixSignals::pd_hotspot_signal_handler(int sig, siginfo_t* info,
                                             ucontext_t* uc, JavaThread* thread) {

  // decide if this trap can be handled by a stub
  address stub = nullptr;

  address pc = nullptr;

  //%note os_trap_1
  if (info != nullptr && uc != nullptr && thread != nullptr) {
    pc = (address) os::Posix::ucontext_get_pc(uc);

    address addr = (address) info->si_addr;

    // Handle ALL stack overflow variations here
    if (sig == SIGSEGV) {
      // check if fault address is within thread stack
      if (thread->is_in_full_stack(addr)) {
        if (os::Posix::handle_stack_overflow(thread, addr, pc, uc, &stub)) {
          return true; // continue
        }
      }
    }

    if (thread->thread_state() == _thread_in_Java) {
      // Java thread running in Java code => find exception handler if any
      // a fault inside compiled code, the interpreter, or a stub

      // A not-entrant nmethod (NativeJump::patch_verified_entry): its verified entry is a
      // "break" with the illegal code.
      if (sig == SIGTRAP && nativeInstruction_at(pc)->is_sigill_not_entrant()) {
        if (TraceTraps) {
          tty->print_cr("trap: not_entrant (SIGTRAP)");
        }
        stub = SharedRuntime::get_handle_wrong_method_stub();
      } else if (sig == SIGSEGV && SafepointMechanism::is_poll_address((address)info->si_addr)) {
        stub = SharedRuntime::get_poll_stub(pc);
      } else if (sig == SIGBUS /* && info->si_code == BUS_OBJERR */) {
        // BugId 4454115: A read from a MappedByteBuffer can fault
        // here if the underlying file has been truncated.
        // Do not crash the VM in such a case.
        CodeBlob* cb = CodeCache::find_blob(pc);
        nmethod* nm = (cb != nullptr) ? cb->as_nmethod_or_null() : nullptr;
        bool is_unsafe_memory_access = (thread->doing_unsafe_access() && UnsafeMemoryAccess::contains_pc(pc));
        if ((nm != nullptr && nm->has_unsafe_access()) || is_unsafe_memory_access) {
          address next_pc = pc + NativeInstruction::instruction_size;
          if (is_unsafe_memory_access) {
            next_pc = UnsafeMemoryAccess::page_error_continue_pc(pc);
          }
          stub = SharedRuntime::handle_unsafe_access(thread, next_pc);
        }
      } else if (sig == SIGTRAP && nativeInstruction_at(pc)->is_stop()) {
        // MacroAssembler::stop: a "break" followed by the message's address.
        const uint32_t* words = (const uint32_t*)(pc + NativeInstruction::instruction_size);
        const char* detail_msg = (const char*)(((uint64_t)words[0] << 32) | words[1]);
        const char* msg = "stop";
        if (TraceTraps) {
          tty->print_cr("trap: %s: (SIGTRAP)", msg);
        }
        VMError::report_and_die(thread, uc, nullptr, 0, msg, "%s", detail_msg);
        ShouldNotReachHere();
      } else if (sig == SIGSEGV &&
                 MacroAssembler::uses_implicit_null_check((void*)addr)) {
        // Determination of interpreter/vtable stub/compiled code null exception
        stub = SharedRuntime::continuation_for_implicit_exception(thread, pc, SharedRuntime::IMPLICIT_NULL);
      }
    } else if ((thread->thread_state() == _thread_in_vm ||
                thread->thread_state() == _thread_in_native) &&
               sig == SIGBUS && /* info->si_code == BUS_OBJERR && */
               thread->doing_unsafe_access()) {
      address next_pc = pc + NativeInstruction::instruction_size;
      if (UnsafeMemoryAccess::contains_pc(pc)) {
        next_pc = UnsafeMemoryAccess::page_error_continue_pc(pc);
      }
      stub = SharedRuntime::handle_unsafe_access(thread, next_pc);
    }

    // jni_fast_Get<Primitive>Field can trap at certain pc's if a GC kicks in
    // and the heap gets shrunk before the field access.
    if ((sig == SIGSEGV) || (sig == SIGBUS)) {
      address addr_slow = JNI_FastGetField::find_slowcase_pc(pc);
      if (addr_slow != (address)-1) {
        stub = addr_slow;
      }
    }
  }

  if (stub != nullptr) {
    // save all thread context in case we need to restore it
    if (thread != nullptr) {
      thread->set_saved_exception_pc(pc);
    }

    os::Posix::ucontext_set_pc(uc, stub);
    return true;
  }

  return false;
}

void os::Irix::init_thread_fpu_state(void) {
  // IRIX starts processes with the FP control register's FS bit set (flush subnormal
  // results to zero), which breaks Java's gradual underflow: 4.9E-324 parsed as 0.0
  // (tools/gate/FINDINGS.md, FP). Clear it; threads created afterwards inherit it.
  unsigned int fcsr;
  __asm__ volatile("cfc1 %0, $31" : "=r"(fcsr));
  fcsr &= ~0x01000000u;   // FPCSR_FLUSH_ZERO
  __asm__ volatile("ctc1 %0, $31" : : "r"(fcsr));
}

///////////////////////////////////////////////////////////////////////////////
// thread stack

size_t os::_compiler_thread_min_stack_allowed = 64 * K;
size_t os::_java_thread_min_stack_allowed = 64 * K;
size_t os::_vm_internal_thread_min_stack_allowed = 64 * K;

size_t os::Posix::default_stack_size(os::ThreadType thr_type) {
#ifdef _LP64
  size_t s = (thr_type == os::compiler_thread ? 4 * M : 1 * M);
#else
  size_t s = (thr_type == os::compiler_thread ? 2 * M : 512 * K);
#endif // _LP64
  return s;
}

void os::current_stack_base_and_size(address* base, size_t* size) {
  // No pthread_getattr_np/pthread_attr_getstack on IRIX: the /proc (PIOCMAP)
  // mapping that holds sp is exactly the thread's stack; libpthread's guard
  // pages are a separate mapping below it (tools/gate/stackprobe.c).
  address sp = os::current_stack_pointer();
  address bottom;
  size_t mapped;
  bool is_stack;
  if (!os::Irix::mapping_containing(sp, &bottom, &mapped, &is_stack)) {
    fatal("Cannot locate the current thread's stack mapping");
  }
  *base = bottom + mapped;
  if (is_stack) {
    // The primordial thread's stack grows on demand (MA_STACK) up to
    // RLIMIT_STACK below its top; the mapping is only what is touched so far.
    struct rlimit rlim;
    size_t limit = 8 * M;
    if (getrlimit(RLIMIT_STACK, &rlim) == 0 && rlim.rlim_cur != RLIM_INFINITY) {
      limit = (size_t)rlim.rlim_cur;
    }
    // Keep a page of slack below, as Linux does for its primordial thread.
    limit = align_down(MIN2(limit, (size_t)(64 * M)), os::vm_page_size()) - os::vm_page_size();
    *size = MAX2(limit, mapped);
  } else {
    // libpthread mmaps stacks over 320K by themselves and keeps a save area 16 bytes
    // below the top (eoe/lib/libpthread/src/stk.c): the mapping's total size, then the
    // guard size. The /proc mapping can be larger than the stack (IRIX merges adjacent
    // regions), so take the bounds from the save area when it is consistent.
    const uintptr_t* save = (const uintptr_t*)(*base - 16);
    uintptr_t total = save[0];
    uintptr_t guard = save[1];
    log_debug(os, thread)("stack mapping [" PTR_FORMAT ", " PTR_FORMAT "), save area 0x%zx, 0x%zx",
                          p2i(bottom), p2i(*base), (size_t)total, (size_t)guard);
    if (total > 20 * 16 * K && total <= mapped + guard && guard < total &&
        is_aligned(total, os::vm_page_size()) && is_aligned(guard, os::vm_page_size())) {
      *size = total - guard;
    } else {
      *size = mapped;
    }
  }
  assert(os::current_stack_pointer() >= *base - *size &&
         os::current_stack_pointer() < *base, "just checking");
}

/////////////////////////////////////////////////////////////////////////////
// helper functions for fatal error handler

void os::print_context(outputStream* st, const void* ucVoid) {
  if (ucVoid == nullptr) {
    return;
  }
  const ucontext_t* uc = (const ucontext_t*)ucVoid;
  const greg_t* g = uc->uc_mcontext.gregs;
  st->print_cr("Registers:");
  static const char* names[32] = {
    "zero", "at", "v0", "v1", "a0", "a1", "a2", "a3",
    "a4", "a5", "a6", "a7", "t0", "t1", "t2", "t3",
    "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
    "t8", "t9", "k0", "k1", "gp", "sp", "s8", "ra" };
  for (int i = 0; i < 32; i++) {
    st->print("%-4s=" INTPTR_FORMAT "%s", names[i], (intptr_t)g[i], (i % 4 == 3) ? "\n" : "  ");
  }
  st->print_cr("epc =" INTPTR_FORMAT "  cause=" INTPTR_FORMAT "  sr=" INTPTR_FORMAT,
               (intptr_t)g[CTX_EPC], (intptr_t)g[CTX_CAUSE], (intptr_t)g[CTX_SR]);
  st->print_cr("mdlo=" INTPTR_FORMAT "  mdhi=" INTPTR_FORMAT, (intptr_t)g[CTX_MDLO], (intptr_t)g[CTX_MDHI]);
  st->cr();
}

void os::print_register_info(outputStream *st, const void *context, int& continuation) {
  if (context == nullptr) {
    return;
  }
  const ucontext_t* uc = (const ucontext_t*)context;
  const greg_t* g = uc->uc_mcontext.gregs;
  const int register_count = 32;
  int n = continuation;
  assert(n >= 0 && n <= register_count, "Invalid continuation value");
  while (n < register_count) {
    // Update continuation with next index before printing location
    continuation = n + 1;
    st->print("r%-2d=", n);
    print_location(st, (intptr_t)g[n]);
    ++n;
  }
}

/////////////////////////////////////////////////////////////////////////////
// Stubs for things that would be in linux_zero.s if it existed.
// You probably want to disassemble these monkeys to check they're ok.

// Element copies that never tear an element (Java arraycopy of shorts, ints, longs and
// narrow oops). When source and destination are equally aligned mod 8 the middle goes as
// aligned 64-bit words, four a turn: each element lies inside one word, so it still moves
// in one access. Volatile accesses keep GCC from turning the loops into memmove calls (whose
// byte copies could tear). Overlap-safe: forwards when from > to, else backwards.
template <typename T>
static inline void irix_conjoint_atomic(const T* from, T* to, size_t count) {
  typedef volatile uint64_t W;
  if (from == to || count == 0) {
    return;
  }
  const size_t es = sizeof(T);
  const bool words = sizeof(T) < 8 && count * es >= 32 &&
                     (((uintptr_t)from ^ (uintptr_t)to) & 7) == 0;
  const volatile T* f;
  volatile T* t;
  if (from > to) {
    f = from; t = to;
    const volatile T* end = from + count;
    if (words) {
      while (((uintptr_t)f & 7) != 0) {
        *t++ = *f++;
      }
      const volatile T* wend = (const volatile T*)((uintptr_t)end & ~(uintptr_t)7);
      while ((const char*)wend - (const char*)f >= 32) {
        W* wt = (W*)t; const W* wf = (const W*)f;
        uint64_t a0 = wf[0], a1 = wf[1], a2 = wf[2], a3 = wf[3];
        wt[0] = a0; wt[1] = a1; wt[2] = a2; wt[3] = a3;
        f += 32 / es; t += 32 / es;
      }
      while (f < wend) {
        *(W*)t = *(const W*)f;
        f += 8 / es; t += 8 / es;
      }
    }
    while (f < end) {
      *t++ = *f++;
    }
  } else {
    f = from + count; t = to + count;          // one past the end, going down
    if (words) {
      while (((uintptr_t)f & 7) != 0) {
        *--t = *--f;
      }
      const volatile T* wstart = (const volatile T*)(((uintptr_t)from + 7) & ~(uintptr_t)7);
      while ((const char*)f - (const char*)wstart >= 32) {
        f -= 32 / es; t -= 32 / es;
        W* wt = (W*)t; const W* wf = (const W*)f;
        uint64_t a3 = wf[3], a2 = wf[2], a1 = wf[1], a0 = wf[0];
        wt[3] = a3; wt[2] = a2; wt[1] = a1; wt[0] = a0;
      }
      while (f > wstart) {
        f -= 8 / es; t -= 8 / es;
        *(W*)t = *(const W*)f;
      }
    }
    while (f > from) {
      *--t = *--f;
    }
  }
}

extern "C" {
  int SpinPause() {
      return -1; // silence compile warnings
  }


  void _Copy_conjoint_jshorts_atomic(const jshort* from, jshort* to, size_t count) {
    irix_conjoint_atomic(from, to, count);
  }
  void _Copy_conjoint_jints_atomic(const jint* from, jint* to, size_t count) {
    irix_conjoint_atomic(from, to, count);
  }
  void _Copy_conjoint_jlongs_atomic(const jlong* from, jlong* to, size_t count) {
    irix_conjoint_atomic(from, to, count);       // 64-bit loads and stores (N64)
  }

  void _Copy_arrayof_conjoint_bytes(const HeapWord* from,
                                    HeapWord* to,
                                    size_t    count) {
    memmove(to, from, count);
  }
  void _Copy_arrayof_conjoint_jshorts(const HeapWord* from,
                                      HeapWord* to,
                                      size_t    count) {
    memmove(to, from, count * 2);
  }
  void _Copy_arrayof_conjoint_jints(const HeapWord* from,
                                    HeapWord* to,
                                    size_t    count) {
    memmove(to, from, count * 4);
  }
  void _Copy_arrayof_conjoint_jlongs(const HeapWord* from,
                                     HeapWord* to,
                                     size_t    count) {
    memmove(to, from, count * 8);
  }
};

#ifndef PRODUCT
void os::verify_stack_alignment() {
}
#endif

int os::extra_bang_size_in_bytes() {
  // Zero does not require an additional stack banging.
  return 0;
}

void os::setup_fpu() {}
