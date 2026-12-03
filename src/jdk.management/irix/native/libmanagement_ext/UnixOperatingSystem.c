/*
 * Copyright (c) 2008, 2022, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2015, 2020 SAP SE. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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
 */

/*
 * IRIX: system and per-CPU load from the kernel's CPU tick counters,
 * sysmp(MP_SAGET[1], MPSA_SINFO) (no privilege needed; what osview and sar
 * read), and this process's ticks from times(2). As on Linux, each load is
 * the share of ticks since the previous call (since the first call, for the
 * first one), and the process load is its ticks over all CPUs' ticks.
 */

#include <jni.h>
#include "com_sun_management_internal_OperatingSystemImpl.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/sysinfo.h>
#include <sys/sysmp.h>
#include <sys/times.h>

#define NS_PER_SEC 1000000000

typedef struct {
    uint64_t used;    /* busy ticks: user, kernel, interrupts, sxbrk */
    uint64_t total;   /* all ticks, idle and I/O wait included */
} ticks;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int nprocs = -1;            /* configured CPUs, once known */
static ticks prev_all;             /* all CPUs, for getCpuLoad0 */
static ticks prev_jvm_all;         /* all CPUs, for getProcessCpuLoad0 */
static uint64_t prev_jvm;          /* this process's ticks */
static ticks *prev_cpu;            /* per CPU, nprocs of them */
static int initialized = 0;

/* Ticks of one CPU (cpu >= 0) or all summed (cpu == -1); 0 or -1. */
static int get_ticks(int cpu, ticks *t) {
    struct sysinfo si;
    int rc = cpu < 0 ? sysmp(MP_SAGET, MPSA_SINFO, (char *)&si, (int)sizeof si)
                     : sysmp(MP_SAGET1, MPSA_SINFO, (char *)&si, (int)sizeof si, cpu);
    if (rc < 0) {
        return -1;
    }
    t->used = (uint64_t)si.cpu[CPU_USER] + (uint64_t)si.cpu[CPU_KERNEL]
            + (uint64_t)si.cpu[CPU_INTR] + (uint64_t)si.cpu[CPU_SXBRK];
    t->total = t->used + (uint64_t)si.cpu[CPU_IDLE] + (uint64_t)si.cpu[CPU_WAIT];
    return 0;
}

/* This process's user + system ticks. */
static uint64_t jvm_ticks(void) {
    struct tms t;
    if (times(&t) == (clock_t)-1) {
        return 0;
    }
    return (uint64_t)t.tms_utime + (uint64_t)t.tms_stime;
}

/* Called with lock held; 0 when ready. */
static int init_locked(void) {
    int i;
    if (initialized) {
        return initialized > 0 ? 0 : -1;
    }
    initialized = -1;
    nprocs = (int)sysmp(MP_NPROCS);
    if (nprocs <= 0) {
        return -1;
    }
    prev_cpu = (ticks *)calloc((size_t)nprocs, sizeof(ticks));
    if (prev_cpu == NULL || get_ticks(-1, &prev_all) < 0) {
        return -1;
    }
    prev_jvm_all = prev_all;
    prev_jvm = jvm_ticks();
    for (i = 0; i < nprocs; i++) {
        get_ticks(i, &prev_cpu[i]);
    }
    initialized = 1;
    return 0;
}

static double ratio(uint64_t used, uint64_t total) {
    double r;
    if (total == 0) {
        return 0.0;
    }
    r = (double)used / (double)total;
    return r < 0.0 ? 0.0 : (r > 1.0 ? 1.0 : r);
}

/* Busy share of CPU cpu (or all, -1) since the previous call; -1.0 if unknown. */
static double cpu_load(int cpu) {
    ticks now, *prev;
    double load = -1.0;
    pthread_mutex_lock(&lock);
    if (init_locked() == 0 && cpu < nprocs) {
        prev = cpu < 0 ? &prev_all : &prev_cpu[cpu];
        if (get_ticks(cpu, &now) == 0) {
            load = ratio(now.used - prev->used, now.total - prev->total);
            *prev = now;
        }
    }
    pthread_mutex_unlock(&lock);
    return load;
}

JNIEXPORT jdouble JNICALL
Java_com_sun_management_internal_OperatingSystemImpl_getCpuLoad0
(JNIEnv *env, jobject dummy)
{
    return cpu_load(-1);
}

JNIEXPORT jdouble JNICALL
Java_com_sun_management_internal_OperatingSystemImpl_getProcessCpuLoad0
(JNIEnv *env, jobject dummy)
{
    ticks now;
    uint64_t jvm;
    double load = -1.0;
    pthread_mutex_lock(&lock);
    if (init_locked() == 0 && get_ticks(-1, &now) == 0) {
        jvm = jvm_ticks();
        load = ratio(jvm - prev_jvm, now.total - prev_jvm_all.total);
        prev_jvm = jvm;
        prev_jvm_all = now;
    }
    pthread_mutex_unlock(&lock);
    return load;
}

JNIEXPORT jdouble JNICALL
Java_com_sun_management_internal_OperatingSystemImpl_getSingleCpuLoad0
(JNIEnv *env, jobject dummy, jint cpu_number)
{
    if (cpu_number < 0) {
        return -1.0;
    }
    return cpu_load(cpu_number);
}

// The host's CPU ticks since boot (all CPUs) in nanoseconds
JNIEXPORT jlong JNICALL
Java_com_sun_management_internal_OperatingSystemImpl_getHostTotalCpuTicks0
(JNIEnv *env, jobject mbean)
{
    ticks t;
    long hz = sysconf(_SC_CLK_TCK);
    if (get_ticks(-1, &t) < 0 || hz <= 0) {
        return -1;
    }
    return (jlong)t.total * (NS_PER_SEC / hz);
}

JNIEXPORT jint JNICALL
Java_com_sun_management_internal_OperatingSystemImpl_getHostConfiguredCpuCount0
(JNIEnv *env, jobject mbean)
{
    long n = sysconf(_SC_NPROC_CONF);
    return n > 0 ? (jint)n : -1;
}

JNIEXPORT jint JNICALL
Java_com_sun_management_internal_OperatingSystemImpl_getHostOnlineCpuCount0
(JNIEnv *env, jobject mbean)
{
    long n = sysconf(_SC_NPROC_ONLN);
    return n > 0 ? (jint)n : 1;
}
