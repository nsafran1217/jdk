/*
 * Copyright (c) 2003, 2020, Oracle and/or its affiliates. All rights reserved.
 * Copyright 2007, 2008, 2009 Red Hat, Inc.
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

#ifndef OS_CPU_IRIX_MIPS_ORDERACCESS_IRIX_MIPS_HPP
#define OS_CPU_IRIX_MIPS_ORDERACCESS_IRIX_MIPS_HPP

// Included in orderAccess.hpp header file.

// MIPS IV has one barrier, sync (GCC's __sync_synchronize emits it), so every ordering
// constraint uses it. The R10000 family is documented as sequentially consistent, which
// would make most of these unnecessary; that is unverified, so this stays conservative.
#define MIPS_SYNC __sync_synchronize()
// The name atomic_irix_mips.hpp (from the Zero port) uses.
#define FULL_MEM_BARRIER MIPS_SYNC

inline void OrderAccess::loadload()   { MIPS_SYNC; }
inline void OrderAccess::storestore() { MIPS_SYNC; }
inline void OrderAccess::loadstore()  { MIPS_SYNC; }
inline void OrderAccess::storeload()  { MIPS_SYNC; }

inline void OrderAccess::acquire()    { MIPS_SYNC; }
inline void OrderAccess::release()    { MIPS_SYNC; }

inline void OrderAccess::fence()      { MIPS_SYNC; }
// Code is published with cacheflush(2) (ICache), which makes it visible to all CPUs.
inline void OrderAccess::cross_modify_fence_impl() { }

#endif // OS_CPU_IRIX_MIPS_ORDERACCESS_IRIX_MIPS_HPP
