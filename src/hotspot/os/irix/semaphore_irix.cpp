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

#include "os_posix.hpp"
#include "runtime/os.hpp"
#include "semaphore_irix.hpp"
#include "utilities/debug.hpp"

#include <errno.h>
#include <time.h>

IrixSemaphore::IrixSemaphore(uint value) : _count(value) {
  int ret = pthread_mutex_init(&_mutex, nullptr);
  guarantee(ret == 0, "pthread_mutex_init failed: %d", ret);
  ret = pthread_cond_init(&_cond, nullptr);
  guarantee(ret == 0, "pthread_cond_init failed: %d", ret);
}

IrixSemaphore::~IrixSemaphore() {
  pthread_cond_destroy(&_cond);
  pthread_mutex_destroy(&_mutex);
}

void IrixSemaphore::signal(uint count) {
  pthread_mutex_lock(&_mutex);
  _count += count;
  if (count == 1) {
    pthread_cond_signal(&_cond);
  } else {
    pthread_cond_broadcast(&_cond);
  }
  pthread_mutex_unlock(&_mutex);
}

void IrixSemaphore::wait() {
  pthread_mutex_lock(&_mutex);
  while (_count == 0) {
    int ret = pthread_cond_wait(&_cond, &_mutex);
    assert(ret == 0 || ret == EINTR, "pthread_cond_wait failed: %d", ret);
  }
  _count--;
  pthread_mutex_unlock(&_mutex);
}

bool IrixSemaphore::trywait() {
  pthread_mutex_lock(&_mutex);
  bool got = _count > 0;
  if (got) {
    _count--;
  }
  pthread_mutex_unlock(&_mutex);
  return got;
}

bool IrixSemaphore::timedwait(int64_t millis) {
  struct timespec ts;
  os::Posix::to_RTC_abstime(&ts, millis);
  return timedwait(ts);
}

bool IrixSemaphore::timedwait(struct timespec ts) {
  pthread_mutex_lock(&_mutex);
  while (_count == 0) {
    int ret = pthread_cond_timedwait(&_cond, &_mutex, &ts);
    if (ret == ETIMEDOUT) {
      break;
    }
    assert(ret == 0 || ret == EINTR, "pthread_cond_timedwait failed: %d", ret);
  }
  bool got = _count > 0;
  if (got) {
    _count--;
  }
  pthread_mutex_unlock(&_mutex);
  return got;
}
