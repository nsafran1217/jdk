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


#ifndef CPU_MIPS_VM_VERSION_MIPS_HPP
#define CPU_MIPS_VM_VERSION_MIPS_HPP

#include "runtime/abstract_vm_version.hpp"
#include "runtime/globals_extension.hpp"

class VM_Version : public Abstract_VM_Version {
 public:
  // clinit_barrier (macroAssembler_mips.cpp) checks InstanceKlass::_init_thread inline.
  constexpr static bool supports_fast_class_init_checks() { return true; }

  static void initialize();
  // Before ergonomics: address-space defaults for IRIX (vm_version_mips.cpp).
  static void init_before_ergo();

  constexpr static bool supports_stack_watermark_barrier() { return true; }
  // lightweight_lock (from riscv) pushes recursive locks as consecutive lock-stack entries.
  constexpr static bool supports_recursive_lightweight_locking() { return true; }

  static void initialize_cpu_information(void);

  static bool profile_all_receivers_at_type_check() { return false; }
};

#endif // CPU_MIPS_VM_VERSION_MIPS_HPP
