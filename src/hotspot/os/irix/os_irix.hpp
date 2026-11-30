/*
 * Copyright (c) 1999, 2025, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026. IRIX port.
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

#ifndef OS_IRIX_OS_IRIX_HPP
#define OS_IRIX_OS_IRIX_HPP

#include "runtime/os.hpp"

// IRIX 6.5 (N64) specific interface. Derived from os/bsd; the SVR4 pieces
// (/dev/zero mappings, /proc) follow the Solaris port removed by JEP 381.

class os::Irix {
  friend class os;

  static julong _physical_memory;
  static pthread_t _main_thread;
  static int _dev_zero_fd;

 protected:

  static julong available_memory();
  static julong physical_memory() { return _physical_memory; }
  static void initialize_system_info();

 public:

  static void init_thread_fpu_state();
  static pthread_t main_thread(void)                                { return _main_thread; }

  // IRIX has no MAP_ANONYMOUS: anonymous memory is a private mapping of /dev/zero.
  static int dev_zero_fd();

  // The /proc (PIOCMAP) mapping that contains addr: [*bottom, *bottom + *size).
  // *is_stack is set if it is the auto-growing (primordial thread) stack.
  static bool mapping_containing(address addr, address* bottom, size_t* size, bool* is_stack);

  static intptr_t* ucontext_get_sp(const ucontext_t* uc);
  static intptr_t* ucontext_get_fp(const ucontext_t* uc);

  static void clock_init(void);

  static void *dlopen_helper(const char *path, int mode, char *ebuf, int ebuflen);

  static void print_uptime_info(outputStream* st);
};

#endif // OS_IRIX_OS_IRIX_HPP
