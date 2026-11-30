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


#include "defs.S.inc"

    # Support for int SafeFetch32(int* address, int defaultval) and
    # intptr_t SafeFetchN(intptr_t* address, intptr_t defaultval).
    #
    #  $a0 : address
    #  $a1 : defaultval
    #
    # If the load at _fault traps, the signal handler resumes at _continuation, which
    # returns defaultval. The result is set in jr's delay slot.

    .text
    .set noreorder
    .set noat

DECLARE_FUNC(SafeFetch32_impl):
DECLARE_FUNC(_SafeFetch32_fault):
    lw      $2, 0($4)
    jr      $31
    nop
DECLARE_FUNC(_SafeFetch32_continuation):
    jr      $31
    move    $2, $5

DECLARE_FUNC(SafeFetchN_impl):
DECLARE_FUNC(_SafeFetchN_fault):
    ld      $2, 0($4)
    jr      $31
    nop
DECLARE_FUNC(_SafeFetchN_continuation):
    jr      $31
    move    $2, $5
