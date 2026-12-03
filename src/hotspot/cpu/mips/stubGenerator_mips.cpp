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
#include "gc/shared/barrierSet.hpp"
#include "utilities/copy.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "gc/shared/modRefBarrierSet.inline.hpp"
#include "gc/shared/barrierSetAssembler.hpp"
#include "gc/shared/barrierSetNMethod.hpp"
#include "oops/compressedOops.inline.hpp"
#include "oops/klass.inline.hpp"
#include "oops/objArrayKlass.hpp"
#include "oops/typeArrayKlass.hpp"
#include "runtime/frame.inline.hpp"
#include "runtime/javaThread.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubCodeGenerator.hpp"
#include "runtime/stubRoutines.hpp"

// The M1-1 scaffold: the generators exist but emit nothing yet. call_stub,
// catch_exception, forward_exception and the minimal arraycopy stubs are M1-2
// (JIT-SCOPE.md); the optional intrinsics stay off (vm_version_mips.cpp).

#define __ _masm->

// Object array copies, until this port has assembly copy stubs. The shared C fallbacks
// (StubRoutines::oop_copy and friends) are raw: no GC barrier, so Serial GC lost card marks
// for old->young stores; and the arrayof_ ones copy full words even with compressed oops,
// overrunning the destination by 4 bytes per element. This copies elements of the heap's
// oop size (overlap-safe, atomic per element) and card-marks the destination.
JRT_LEAF(void, mips_oop_arraycopy(HeapWord* src, HeapWord* dst, size_t count))
  if (count == 0) {
    return;
  }
  if (UseCompressedOops) {
    Copy::conjoint_oops_atomic((narrowOop*)src, (narrowOop*)dst, count);
  } else {
    Copy::conjoint_oops_atomic((oop*)src, (oop*)dst, count);
  }
  BarrierSet* bs = BarrierSet::barrier_set();
  if (bs->is_a(BarrierSet::ModRef)) {
    barrier_set_cast<ModRefBarrierSet>(bs)->write_ref_array(dst, count);
  }
JRT_END

// StubRoutines::checkcast_arraycopy, in C (C1 and C2 call it as a leaf): copies count oops
// forwards from src to dst (different arrays), checking that each non-null one is a ckval;
// stops at the first that is not. Returns 0 when all were copied, else ~K for K copied: the
// caller's slow path does the rest and throws. Without it, C2 sent every such copy
// (Collection.toArray(T[]), ...) through the runtime's System.arraycopy. ckoff (ckval's
// super_check_offset) is not needed: is_subtype_of reads it.
JRT_LEAF(jint, mips_checkcast_arraycopy(HeapWord* src, HeapWord* dst, size_t count,
                                        size_t ckoff, Klass* ckval))
  size_t i = 0;
  if (UseCompressedOops) {
    narrowOop* s = (narrowOop*)src;
    narrowOop* d = (narrowOop*)dst;
    for (; i < count; i++) {
      narrowOop n = s[i];
      if (!CompressedOops::is_null(n) &&
          !CompressedOops::decode_raw_not_null(n)->klass()->is_subtype_of(ckval)) {
        break;
      }
      d[i] = n;
    }
  } else {
    oopDesc** s = (oopDesc**)src;
    oopDesc** d = (oopDesc**)dst;
    for (; i < count; i++) {
      oopDesc* o = s[i];
      if (o != nullptr && !o->klass()->is_subtype_of(ckval)) {
        break;
      }
      d[i] = o;
    }
  }
  if (i > 0) {
    BarrierSet* bs = BarrierSet::barrier_set();
    if (bs->is_a(BarrierSet::ModRef)) {
      barrier_set_cast<ModRefBarrierSet>(bs)->write_ref_array(dst, i);
    }
  }
  return i == count ? 0 : ~(jint)i;
JRT_END

// StubRoutines::generic_arraycopy, in C: System.arraycopy when the compiler doesn't know the
// arrays' types. Returns 0 when done, -1 when a check fails (the caller's slow path, the
// runtime's System.arraycopy, then throws), ~K when an object copy stopped after K elements.
JRT_LEAF(jint, mips_generic_arraycopy(oopDesc* src, jint src_pos, oopDesc* dst, jint dst_pos,
                                      jint length))
  if (src == nullptr || dst == nullptr || src_pos < 0 || dst_pos < 0 || length < 0) {
    return -1;
  }
  Klass* sk = src->klass();
  Klass* dk = dst->klass();
  if (!sk->is_array_klass() || !dk->is_array_klass()) {
    return -1;
  }
  arrayOop s = (arrayOop)src;
  arrayOop d = (arrayOop)dst;
  if ((jlong)src_pos + length > s->length() || (jlong)dst_pos + length > d->length()) {
    return -1;
  }
  if (sk->is_typeArray_klass()) {
    if (sk != dk) {
      return -1;
    }
    BasicType t = TypeArrayKlass::cast(sk)->element_type();
    int es = type2aelembytes(t);
    address from = (address)src + arrayOopDesc::base_offset_in_bytes(t) + (size_t)src_pos * es;
    address to   = (address)dst + arrayOopDesc::base_offset_in_bytes(t) + (size_t)dst_pos * es;
    switch (es) {
      case 1: Copy::conjoint_jbytes(from, to, length); break;
      case 2: Copy::conjoint_jshorts_atomic((jshort*)from, (jshort*)to, length); break;
      case 4: Copy::conjoint_jints_atomic((jint*)from, (jint*)to, length); break;
      case 8: Copy::conjoint_jlongs_atomic((jlong*)from, (jlong*)to, length); break;
      default: ShouldNotReachHere();
    }
    return 0;
  }
  if (!sk->is_objArray_klass() || !dk->is_objArray_klass()) {
    return -1;
  }
  if (length == 0) {
    return 0;
  }
  HeapWord* from = (HeapWord*)((address)src + arrayOopDesc::base_offset_in_bytes(T_OBJECT) + (size_t)src_pos * heapOopSize);
  HeapWord* to   = (HeapWord*)((address)dst + arrayOopDesc::base_offset_in_bytes(T_OBJECT) + (size_t)dst_pos * heapOopSize);
  if (sk == dk || sk->is_subtype_of(dk)) {
    mips_oop_arraycopy(from, to, length);
    return 0;
  }
  return mips_checkcast_arraycopy(from, to, length, 0, ObjArrayKlass::cast(dk)->element_klass());
JRT_END

class StubGenerator: public StubCodeGenerator {
 private:

  // Call stubs are used to call Java from C.
  //
  // Arguments (N64):
  //    a0: call wrapper address            address
  //    a1: result                          address
  //    a2: result type                     BasicType
  //    a3: method                          Method*
  //    a4: (interpreter) entry point       address
  //    a5: parameters                      intptr_t*
  //    a6: parameter size (in words)       int
  //    a7: thread                          Thread*
  //
  // The frame, in words from fp (frame_mips.hpp: entry_frame_call_wrapper_offset,
  // entry_frame_after_call_words):
  //
  //  -1 ra, -2 fp (enter), -3 thread .. -10 call wrapper (the arguments),
  //  -11 gp, -12..-19 s0..s7, -20..-27 f24..f31, -28 FCSR  <- sp after the call
  enum call_stub_layout {
    sp_after_call_off  = -28,

    fcsr_off           = sp_after_call_off,
    f31_off            = -27,
    f24_off            = -20,
    s7_off             = -19,
    s0_off             = -12,
    gp_off             = -11,

    call_wrapper_off   = -10,
    result_off         = -9,
    result_type_off    = -8,
    method_off         = -7,
    entry_point_off    = -6,
    parameters_off     = -5,
    parameter_size_off = -4,
    thread_off         = -3,
    fp_f               = -2,
    retaddr_off        = -1,
  };

  address generate_call_stub(address& return_address) {
    assert((int)frame::entry_frame_after_call_words == -(int)sp_after_call_off + 1 &&
           (int)frame::entry_frame_call_wrapper_offset == (int)call_wrapper_off,
           "adjust this code");

    StubGenStubId stub_id = StubGenStubId::call_stub_id;
    StubCodeMark mark(this, stub_id);
    address start = __ pc();

    const Address call_wrapper  (fp, call_wrapper_off   * wordSize);
    const Address result        (fp, result_off         * wordSize);
    const Address result_type   (fp, result_type_off    * wordSize);
    const Address method        (fp, method_off         * wordSize);
    const Address entry_point   (fp, entry_point_off    * wordSize);
    const Address parameters    (fp, parameters_off     * wordSize);
    const Address parameter_size(fp, parameter_size_off * wordSize);
    const Address thread        (fp, thread_off         * wordSize);
    const Address fcsr_save     (fp, fcsr_off           * wordSize);
    const Address gp_save       (fp, gp_off             * wordSize);

    // set up frame and move sp to end of save area
    __ enter();
    __ daddiu(sp, fp, sp_after_call_off * wordSize);

    // save register parameters and the callee-saved registers
    __ sd(c_rarg7, thread);
    __ sw(c_rarg6, parameter_size);
    __ sd(c_rarg5, parameters);
    __ sd(c_rarg4, entry_point);
    __ sd(c_rarg3, method);
    __ sd(c_rarg2, result_type);
    __ sd(c_rarg1, result);
    __ sd(c_rarg0, call_wrapper);

    __ sd(gp, gp_save);
    for (int i = 0; i < 8; i++) {
      __ sd(as_Register(16 + i), Address(fp, (s0_off - i) * wordSize));
    }
    for (int i = 0; i < 8; i++) {
      __ sdc1(as_FloatRegister(24 + i), Address(fp, (f24_off - i) * wordSize));
    }

    // FCSR: save, then Java's state: round to nearest, no traps, no flush to zero.
    __ cfc1(t0, 31);
    __ sd(t0, fcsr_save);
    __ ctc1(zr, 31);

    // install Java thread and method in their registers now we have saved
    // whatever values they held
    __ mov(xthread, c_rarg7);
    __ mov(xmethod, c_rarg3);

    // set up the heapbase register
    __ reinit_heapbase();

#ifdef ASSERT
    // make sure we have no pending exceptions
    {
      Label L;
      __ ld(t0, Address(xthread, in_bytes(Thread::pending_exception_offset())));
      __ beqz(t0, L);
      __ stop("StubRoutines::call_stub: entered with pending exception");
      __ bind(L);
    }
#endif
    // pass parameters if any: push them on the expression stack, and move sp below
    __ mov(esp, sp);
    __ dsll(t0, c_rarg6, LogBytesPerWord);
    __ dsubu(t0, sp, t0);
    __ daddiu(t1, zr, -2 * wordSize);
    __ and_(sp, t0, t1);

    Label parameters_done, loop;
    __ blez(c_rarg6, parameters_done);
    __ bind(loop);
    __ ld(t0, Address(c_rarg5, 0));
    __ daddiu(c_rarg5, c_rarg5, wordSize);
    __ addiu(c_rarg6, c_rarg6, -1);
    __ daddiu(esp, esp, -wordSize);
    __ sd(t0, Address(esp, 0));
    __ bgtz(c_rarg6, loop);
    __ bind(parameters_done);

    // call Java entry -- passing Method* (xmethod) and the sender sp
    __ mov(rsender_sp, sp);
    __ jalr(c_rarg4);

    // save current address for use by exception handling code
    return_address = __ pc();

    // store result depending on type (everything that is not
    // T_OBJECT, T_LONG, T_FLOAT or T_DOUBLE is treated as T_INT):
    // integral results in $v0, floating results in $f0
    __ ld(t1, result);
    Label is_long, is_float, is_double, exit;
    __ ld(t2, result_type);
    __ daddiu(t0, zr, (u1)T_OBJECT);
    __ beq(t2, t0, is_long);
    __ daddiu(t0, zr, (u1)T_LONG);
    __ beq(t2, t0, is_long);
    __ daddiu(t0, zr, (u1)T_FLOAT);
    __ beq(t2, t0, is_float);
    __ daddiu(t0, zr, (u1)T_DOUBLE);
    __ beq(t2, t0, is_double);

    // handle T_INT case
    __ sw(v0, Address(t1, 0));

    __ bind(exit);

#ifdef ASSERT
    // verify that threads correspond
    {
      Label L;
      __ ld(t0, thread);
      __ beq(xthread, t0, L);
      __ stop("StubRoutines::call_stub: threads must correspond");
      __ bind(L);
    }
#endif

    // restore FCSR and the callee-saved registers
    __ ld(t0, fcsr_save);
    __ ctc1(t0, 31);
    for (int i = 0; i < 8; i++) {
      __ ldc1(as_FloatRegister(24 + i), Address(fp, (f24_off - i) * wordSize));
    }
    for (int i = 0; i < 8; i++) {
      __ ld(as_Register(16 + i), Address(fp, (s0_off - i) * wordSize));
    }
    __ ld(gp, gp_save);

    // leave frame and return to caller
    __ leave();
    __ ret();

    // handle return types different from T_INT
    __ bind(is_long);
    __ sd(v0, Address(t1, 0));
    __ b(exit);

    __ bind(is_float);
    __ swc1(f0, Address(t1, 0));
    __ b(exit);

    __ bind(is_double);
    __ sdc1(f0, Address(t1, 0));
    __ b(exit);

    return start;
  }

  // Return point for a Java call if there's an exception thrown in Java code. The
  // exception is caught and transformed into a pending exception stored in JavaThread
  // that can be tested from within the VM.
  //
  // exception_oop_reg ($v0): exception oop
  address generate_catch_exception() {
    StubGenStubId stub_id = StubGenStubId::catch_exception_id;
    StubCodeMark mark(this, stub_id);
    address start = __ pc();

#ifdef ASSERT
    {
      Label L;
      __ ld(t0, Address(fp, thread_off * wordSize));
      __ beq(xthread, t0, L);
      __ stop("StubRoutines::catch_exception: threads must correspond");
      __ bind(L);
    }
#endif

    // set pending exception
    __ verify_oop(exception_oop_reg);
    __ sd(exception_oop_reg, Address(xthread, Thread::pending_exception_offset()));
    __ li48(t0, (int64_t)(uintptr_t)__FILE__);
    __ sd(t0, Address(xthread, Thread::exception_file_offset()));
    __ li(t0, (int)__LINE__);
    __ sw(t0, Address(xthread, Thread::exception_line_offset()));

    // complete return to VM
    assert(StubRoutines::_call_stub_return_address != nullptr,
           "_call_stub_return_address must have been generated before");
    __ far_jump(StubRoutines::_call_stub_return_address);

    return start;
  }

  // Continuation point for runtime calls returning with a pending exception. The pending
  // exception check happened in the runtime or native call stub. The pending exception in
  // Thread is converted into a Java-level exception.
  //
  // Contract with Java-level exception handlers:
  //   exception_oop_reg ($v0): exception
  //   exception_pc_reg  ($v1): throwing pc
  //
  // NOTE: At entry of this stub, exception-pc must be in ra !!
  address generate_forward_exception() {
    StubGenStubId stub_id = StubGenStubId::forward_exception_id;
    StubCodeMark mark(this, stub_id);
    address start = __ pc();

#ifdef ASSERT
    {
      Label L;
      __ ld(t0, Address(xthread, Thread::pending_exception_offset()));
      __ bnez(t0, L);
      __ stop("StubRoutines::forward exception: no pending exception (1)");
      __ bind(L);
    }
#endif

    // call the VM to find the handler address associated with the caller address; keep
    // the throwing pc (ra) on the stack across the call
    __ daddiu(sp, sp, -2 * wordSize);
    __ sd(ra, Address(sp, 0));
    __ mov(c_rarg1, ra);
    __ call_VM_leaf(CAST_FROM_FN_PTR(address, SharedRuntime::exception_handler_for_return_address),
                    xthread, c_rarg1);
    __ ld(ra, Address(sp, 0));
    __ daddiu(sp, sp, 2 * wordSize);

    // handler in t3, throwing pc in $v1, exception in $v0; clear the pending exception
    __ mov(t3, v0);
    __ mov(exception_pc_reg, ra);
    __ ld(exception_oop_reg, Address(xthread, Thread::pending_exception_offset()));
    __ sd(zr, Address(xthread, Thread::pending_exception_offset()));

#ifdef ASSERT
    {
      Label L;
      __ bnez(exception_oop_reg, L);
      __ stop("StubRoutines::forward exception: no pending exception (2)");
      __ bind(L);
    }
#endif

    // continue at exception handler
    __ verify_oop(exception_oop_reg);
    __ jr(t3);

    return start;
  }

  void generate_initial_stubs() {
    // entry points that exist in all platforms
    StubRoutines::_forward_exception_entry = generate_forward_exception();
    StubRoutines::_call_stub_entry = generate_call_stub(StubRoutines::_call_stub_return_address);
    // is referenced by megamorphic call
    StubRoutines::_catch_exception_entry = generate_catch_exception();
  }

  // Called from an nmethod's entry barrier (BarrierSetAssembler::nmethod_entry_barrier);
  // riscv's. BarrierSetNMethod::deoptimize knows this frame: the four words below enter()'s
  // fp/ra hold the sp, fp, ra and pc to continue with when the nmethod must not be entered.
  address generate_method_entry_barrier() {
    __ align(CodeEntryAlignment);
    StubGenStubId stub_id = StubGenStubId::method_entry_barrier_id;
    StubCodeMark mark(this, stub_id);

    Label deoptimize_label;

    address start = __ pc();

    __ set_last_Java_frame(sp, fp, ra);

    __ enter();
    __ addi(t1, sp, wordSize);

    __ subi(sp, sp, 4 * wordSize);

    __ push_call_clobbered_registers();

    __ mv(c_rarg0, t1);
    __ call_VM_leaf(CAST_FROM_FN_PTR(address, BarrierSetNMethod::nmethod_stub_entry_barrier), 1);

    __ reset_last_Java_frame(true);

    __ mv(t0, v0);

    __ pop_call_clobbered_registers();

    __ bnez(t0, deoptimize_label);

    __ leave();
    __ ret();

    __ bind(deoptimize_label);

    __ ld(t0, Address(sp, 0));
    __ ld(fp, Address(sp, wordSize));
    __ ld(ra, Address(sp, wordSize * 2));
    __ ld(t1, Address(sp, wordSize * 3));

    __ mv(sp, t0);
    __ jr(t1);

    return start;
  }

  void generate_continuation_stubs() {}
  void generate_compiler_stubs() {}
  void generate_final_stubs() {
    address oop_copy = CAST_FROM_FN_PTR(address, mips_oop_arraycopy);
    StubRoutines::_arrayof_oop_disjoint_arraycopy        = oop_copy;
    StubRoutines::_arrayof_oop_arraycopy                 = oop_copy;
    StubRoutines::_arrayof_oop_disjoint_arraycopy_uninit = oop_copy;
    StubRoutines::_arrayof_oop_arraycopy_uninit          = oop_copy;
    StubRoutines::_oop_disjoint_arraycopy                = oop_copy;
    StubRoutines::_oop_arraycopy                         = oop_copy;
    StubRoutines::_oop_disjoint_arraycopy_uninit         = oop_copy;
    StubRoutines::_oop_arraycopy_uninit                  = oop_copy;
    StubRoutines::_checkcast_arraycopy        = CAST_FROM_FN_PTR(address, mips_checkcast_arraycopy);
    StubRoutines::_checkcast_arraycopy_uninit = CAST_FROM_FN_PTR(address, mips_checkcast_arraycopy);
    StubRoutines::_generic_arraycopy          = CAST_FROM_FN_PTR(address, mips_generic_arraycopy);

    BarrierSetNMethod* bs_nm = BarrierSet::barrier_set()->barrier_set_nmethod();
    if (bs_nm != nullptr) {
      StubRoutines::_method_entry_barrier = generate_method_entry_barrier();
    }
  }

 public:
  StubGenerator(CodeBuffer* code, StubGenBlobId blob_id) : StubCodeGenerator(code, blob_id) {
    switch (blob_id) {
    case initial_id:
      generate_initial_stubs();
      break;
    case continuation_id:
      generate_continuation_stubs();
      break;
    case compiler_id:
      generate_compiler_stubs();
      break;
    case final_id:
      generate_final_stubs();
      break;
    default:
      fatal("unexpected blob id: %d", blob_id);
      break;
    };
  }
};

void StubGenerator_generate(CodeBuffer* code, StubGenBlobId blob_id) {
  StubGenerator g(code, blob_id);
}
