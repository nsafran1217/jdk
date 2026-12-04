/*
 * Copyright (c) 2022, Oracle and/or its affiliates. All rights reserved.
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

#include "nio.h"
#include "nio_util.h"

#include "sun_nio_ch_UnixDispatcher.h"

#ifdef IRIX
#include <pthread.h>
#include <signal.h>
#include <time.h>
#define INTERRUPT_SIGNAL (SIGRTMAX - 2)     /* as in NativeThread.c */
#endif

static int preCloseFD = -1;     /* File descriptor to which we dup other fd's
                                   before closing them for real */

static void closeFileDescriptor(JNIEnv *env, int fd) {
    if (fd != -1) {
        int result = close(fd);
        if (result < 0)
            JNU_ThrowIOExceptionWithLastError(env, "Close failed");
    }
}

JNIEXPORT void JNICALL
Java_sun_nio_ch_UnixDispatcher_init(JNIEnv *env, jclass clazz)
{
    int sp[2];
    if (socketpair(PF_UNIX, SOCK_STREAM, 0, sp) < 0) {
        JNU_ThrowIOExceptionWithLastError(env, "socketpair failed");
        return;
    }
    preCloseFD = sp[0];
    close(sp[1]);
}

JNIEXPORT void JNICALL
Java_sun_nio_ch_UnixDispatcher_close0(JNIEnv *env, jclass clazz, jobject fdo)
{
    jint fd = fdval(env, fdo);
    closeFileDescriptor(env, fd);
}

JNIEXPORT void JNICALL
Java_sun_nio_ch_UnixDispatcher_preClose0(JNIEnv *env, jclass clazz, jobject fdo)
{
    jint fd = fdval(env, fdo);
    if (preCloseFD >= 0) {
        if (dup2(preCloseFD, fd) < 0)
            JNU_ThrowIOExceptionWithLastError(env, "dup2 failed");
    }
}

#ifdef IRIX
/*
 * IRIX's dup2 onto a file descriptor waits until the system calls other threads are blocked
 * in on it (poll, accept, read, ...) have returned: preClose0's dup2-then-signal would wait
 * out a timed accept, and hang on an untimed one. Signal the reader and writer first, and
 * keep signalling them from a helper thread until dup2 returns: a signal that arrives just
 * before a thread enters its system call is lost (that thread then sees the dup2'd fd).
 */
typedef struct {
    pthread_t threads[2];
    int count;
    volatile int done;
} Signaller;

static void signalAll(Signaller *s) {
    int i;
    for (i = 0; i < s->count; i++)
        pthread_kill(s->threads[i], INTERRUPT_SIGNAL);
}

static void *signalUntilDone(void *arg) {
    Signaller *s = (Signaller *)arg;
    struct timespec ts = { 0, 5 * 1000 * 1000 };   /* 5 ms */
    while (!s->done) {
        signalAll(s);
        nanosleep(&ts, NULL);
    }
    return NULL;
}

JNIEXPORT void JNICALL
Java_sun_nio_ch_UnixDispatcher_preCloseAndSignal0(JNIEnv *env, jclass clazz, jobject fdo,
                                                  jlong reader, jlong writer)
{
    jint fd = fdval(env, fdo);
    Signaller s;
    pthread_t helper;
    int helping = 0, rv = 0, err = 0;

    s.count = 0;
    s.done = 0;
    if (reader != 0) s.threads[s.count++] = (pthread_t)reader;
    if (writer != 0) s.threads[s.count++] = (pthread_t)writer;
    if (s.count > 0) {
        signalAll(&s);
        helping = (pthread_create(&helper, NULL, signalUntilDone, &s) == 0);
    }
    if (preCloseFD >= 0)
        rv = dup2(preCloseFD, fd);
    err = errno;
    s.done = 1;
    if (helping)
        pthread_join(helper, NULL);
    if (rv < 0) {
        errno = err;
        JNU_ThrowIOExceptionWithLastError(env, "dup2 failed");
    }
}
#endif
