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

// IRIX 6.5 (N64) port of the os interface, derived from os_bsd.cpp. The SVR4
// pieces (/dev/zero mappings, /proc) follow the Solaris port removed by JEP 381.
// Measured IRIX behaviour this relies on: tools/gate/FINDINGS.md (irix-ports).

#include "classfile/vmSymbols.hpp"
#include "code/vtableStubs.hpp"
#include "compiler/compileBroker.hpp"
#include "compiler/disassembler.hpp"
#include "interpreter/interpreter.hpp"
#include "jvm.h"
#include "jvmtifiles/jvmti.h"
#include "logging/log.hpp"
#include "logging/logStream.hpp"
#include "memory/allocation.inline.hpp"
#include "nmt/memTracker.hpp"
#include "oops/oop.inline.hpp"
#include "os_irix.inline.hpp"
#include "os_posix.inline.hpp"
#include "prims/jniFastGetField.hpp"
#include "prims/jvm_misc.hpp"
#include "runtime/arguments.hpp"
#include "runtime/atomic.hpp"
#include "runtime/globals.hpp"
#include "runtime/globals_extension.hpp"
#include "runtime/interfaceSupport.inline.hpp"
#include "runtime/java.hpp"
#include "runtime/javaCalls.hpp"
#include "runtime/javaThread.hpp"
#include "runtime/mutexLocker.hpp"
#include "runtime/objectMonitor.hpp"
#include "runtime/osInfo.hpp"
#include "runtime/osThread.hpp"
#include "runtime/perfMemory.hpp"
#include "runtime/safefetch.hpp"
#include "runtime/deoptimization.hpp"
#include <sys/pmo.h>
#include "code/nmethod.hpp"
#include "runtime/semaphore.hpp"
#include "runtime/sharedRuntime.hpp"
#include "runtime/stubRoutines.hpp"
#include "runtime/threads.hpp"
#include "code/codeCache.hpp"
#include "runtime/timer.hpp"
#include "services/attachListener.hpp"
#include "services/runtimeService.hpp"
#include "signals_posix.hpp"
#include "utilities/align.hpp"
#include "utilities/decoder.hpp"
#include "utilities/defaultStream.hpp"
#include "utilities/events.hpp"
#include "utilities/growableArray.hpp"
#include "utilities/permitForbiddenFunctions.hpp"
#include "utilities/vmError.hpp"

// put OS-includes here
# include <dlfcn.h>
# include <elf.h>
# include <errno.h>
# include <fcntl.h>
# include <inttypes.h>
# include <poll.h>
# include <pthread.h>
# include <pwd.h>
# include <signal.h>
# include <stdint.h>
# include <stdio.h>
# include <string.h>
# include <sys/ioctl.h>
# include <sys/mman.h>
# include <sys/param.h>
# include <sys/procfs.h>
# include <sys/resource.h>
# include <sys/socket.h>
# include <sys/stat.h>
# include <sys/sysmp.h>
# include <sys/time.h>
# include <sys/times.h>
# include <sys/types.h>
# include <sys/utsname.h>
# include <time.h>
# include <unistd.h>

#define MAX_PATH    (2 * K)

////////////////////////////////////////////////////////////////////////////////
// global variables
julong os::Irix::_physical_memory = 0;
pthread_t os::Irix::_main_thread;
int os::Irix::_dev_zero_fd = -1;

////////////////////////////////////////////////////////////////////////////////
// utility functions

// MPSA_RMINFO, not MPSA_RMINFO64: SGI QuickTransit (IRIX binaries on Linux/IA-64) kills the
// process on the 64-bit request ("Unsupported structure request: 35"). The 32-bit page counts
// hold 64TB of 16KB pages.
static bool read_rminfo(struct rminfo* info) {
  return sysmp(MP_SAGET, MPSA_RMINFO, (char*)info, sizeof(*info)) == 0;
}

julong os::available_memory() {
  return Irix::available_memory();
}

julong os::free_memory() {
  return Irix::available_memory();
}

julong os::Irix::available_memory() {
  struct rminfo info;
  if (read_rminfo(&info)) {
    return (julong)info.availrmem * os::vm_page_size();
  }
  return physical_memory() >> 2;
}

void os::Irix::print_uptime_info(outputStream* st) {
  // No boot time interface worth the trouble (it is in utmpx's BOOT_TIME record).
}

jlong os::total_swap_space() {
  return -1;
}

jlong os::free_swap_space() {
  return -1;
}

julong os::physical_memory() {
  return Irix::physical_memory();
}

size_t os::rss() {
  char path[32];
  jio_snprintf(path, sizeof(path), "/proc/%d", (int)getpid());
  int fd = ::open(path, O_RDONLY);
  if (fd < 0) {
    return 0;
  }
  prpsinfo_t info;
  size_t rss = 0;
  if (::ioctl(fd, PIOCPSINFO, &info) == 0) {
    rss = (size_t)info.pr_rssize * os::vm_page_size();
  }
  ::close(fd);
  return rss;
}

// Cpu architecture string
#ifdef ZERO
static char cpu_arch[] = ZERO_LIBARCH;
#else
static char cpu_arch[] = "mips64";
#endif

void os::Irix::initialize_system_info() {
  int n = (int)sysmp(MP_NAPROCS);
  set_processor_count(n >= 1 ? n : 1);

  struct rminfo info;
  if (read_rminfo(&info)) {
    _physical_memory = (julong)info.physmem * (julong)getpagesize();
  } else {
    _physical_memory = 256 * 1024 * 1024;       // fallback
  }
}

int os::Irix::dev_zero_fd() {
  int fd = Atomic::load(&_dev_zero_fd);
  if (fd < 0) {
    fd = ::open("/dev/zero", O_RDWR);
    guarantee(fd >= 0, "cannot open /dev/zero: %s", os::strerror(errno));
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    int prev = Atomic::cmpxchg(&_dev_zero_fd, -1, fd);
    if (prev >= 0) {
      ::close(fd);
      fd = prev;
    }
  }
  return fd;
}

bool os::Irix::mapping_containing(address addr, address* bottom, size_t* size, bool* is_stack) {
  char path[32];
  jio_snprintf(path, sizeof(path), "/proc/%d", (int)getpid());
  int fd = ::open(path, O_RDONLY);
  if (fd < 0) {
    return false;
  }
  bool found = false;
  int n = 0;
  if (::ioctl(fd, PIOCNMAP, &n) == 0 && n > 0) {
    // PIOCMAP writes n entries plus a terminating zero entry.
    size_t bytes = (size_t)(n + 2) * sizeof(prmap_t);
    prmap_t* map = (prmap_t*)permit_forbidden_function::malloc(bytes);
    if (map != nullptr) {
      memset(map, 0, bytes);
      if (::ioctl(fd, PIOCMAP, map) == 0) {
        for (int i = 0; i <= n && map[i].pr_size != 0; i++) {
          address lo = (address)map[i].pr_vaddr;
          address hi = lo + map[i].pr_size;
          if (addr >= lo && addr < hi) {
            *bottom = lo;
            *size = map[i].pr_size;
            *is_stack = (map[i].pr_mflags & MA_STACK) != 0;
            found = true;
            break;
          }
        }
      }
      permit_forbidden_function::free(map);
    }
  }
  ::close(fd);
  return found;
}

bool os::is_primordial_thread(void) {
  address bottom;
  size_t size;
  bool is_stack = false;
  int dummy;
  return os::Irix::mapping_containing((address)&dummy, &bottom, &size, &is_stack) && is_stack;
}

void os::init_system_properties_values() {
  // The next steps are taken in the product version:
  //
  // Obtain the JAVA_HOME value from the location of libjvm.so.
  // This library should be located at:
  // <JAVA_HOME>/lib/{client|server|zero}/libjvm.so.
  //
  // If "/lib/" appears at the right place in the path, then we
  // assume libjvm.so is installed in a JDK and we use this path.
  //
  // Otherwise exit with message: "Could not create the Java virtual machine."
  //
  // The following extra steps are taken in the debugging version:
  //
  // If "/lib/" does NOT appear at the right place in the path
  // instead of exit check for $JAVA_HOME environment variable.
  //
  // If it is defined and we are able to locate $JAVA_HOME/lib,
  // then we append a fake suffix "hotspot/libjvm.so" to this path so
  // it looks like libjvm.so is installed there
  // <JAVA_HOME>/lib/hotspot/libjvm.so.
  //
  // Otherwise exit.
  //
  // Important note: if the location of libjvm.so changes this
  // code needs to be changed accordingly.

  // N64 libraries live in /usr/lib64 and /lib64 on IRIX.
#ifndef DEFAULT_LIBPATH
  #define DEFAULT_LIBPATH "/usr/lib64:/lib64:/usr/lib"
#endif

// Base path of extensions installed on the system.
#define SYS_EXT_DIR     "/usr/java/packages"
#define EXTENSIONS_DIR  "/lib/ext"

  // Buffer that fits several snprintfs.
  // Note that the space for the colon and the trailing null are provided
  // by the nulls included by the sizeof operator.
  const size_t bufsize =
    MAX2((size_t)MAXPATHLEN,  // For dll_dir & friends.
         (size_t)MAXPATHLEN + sizeof(EXTENSIONS_DIR) + sizeof(SYS_EXT_DIR) + sizeof(EXTENSIONS_DIR)); // extensions dir
  char *buf = NEW_C_HEAP_ARRAY(char, bufsize, mtInternal);

  // sysclasspath, java_home, dll_dir
  {
    char *pslash;
    os::jvm_path(buf, bufsize);

    // Found the full path to libjvm.so.
    // Now cut the path to <java_home> if we can.
    *(strrchr(buf, '/')) = '\0'; // Get rid of /libjvm.so.
    pslash = strrchr(buf, '/');
    if (pslash != nullptr) {
      *pslash = '\0';            // Get rid of /{client|server|zero}.
    }
    Arguments::set_dll_dir(buf);

    if (pslash != nullptr) {
      pslash = strrchr(buf, '/');
      if (pslash != nullptr) {
        *pslash = '\0';          // Get rid of /lib.
      }
    }
    Arguments::set_java_home(buf);
    if (!set_boot_path('/', ':')) {
      vm_exit_during_initialization("Failed setting boot class path.", nullptr);
    }
  }

  // Where to look for native libraries: LD_LIBRARY64_PATH (rld's N64 search path),
  // then LD_LIBRARY_PATH, then the system directories.
  {
    const char *v64 = ::getenv("LD_LIBRARY64_PATH");
    const char *v = ::getenv("LD_LIBRARY_PATH");
    if (v64 == nullptr) { v64 = ""; }
    if (v == nullptr) { v = ""; }
    const size_t ld_library_path_size = strlen(v64) + 1 + strlen(v) + 1 + sizeof(SYS_EXT_DIR) +
            sizeof("/lib/") + strlen(cpu_arch) + sizeof(DEFAULT_LIBPATH) + 1;
    char *ld_library_path = NEW_C_HEAP_ARRAY(char, ld_library_path_size, mtInternal);
    os::snprintf_checked(ld_library_path, ld_library_path_size, "%s%s%s%s" SYS_EXT_DIR "/lib/%s:" DEFAULT_LIBPATH,
                         v64, v64[0] != '\0' ? ":" : "", v, v[0] != '\0' ? ":" : "", cpu_arch);
    Arguments::set_library_path(ld_library_path);
    FREE_C_HEAP_ARRAY(char, ld_library_path);
  }

  // Extensions directories.
  os::snprintf_checked(buf, bufsize, "%s" EXTENSIONS_DIR ":" SYS_EXT_DIR EXTENSIONS_DIR, Arguments::get_java_home());
  Arguments::set_ext_dirs(buf);

  FREE_C_HEAP_ARRAY(char, buf);

#undef SYS_EXT_DIR
#undef EXTENSIONS_DIR
}

//////////////////////////////////////////////////////////////////////////////
// create new thread

// Thread start routine for all newly created threads
static void *thread_native_entry(Thread *thread) {

  thread->record_stack_base_and_size();
  thread->initialize_thread_current();

  OSThread* osthread = thread->osthread();
  Monitor* sync = osthread->startThread_lock();

  osthread->set_thread_id(::pthread_self());

  // initialize signal mask for this thread
  PosixSignals::hotspot_sigmask(thread);

  // initialize floating point control register
  os::Irix::init_thread_fpu_state();

  // handshaking with parent thread
  {
    MutexLocker ml(sync, Mutex::_no_safepoint_check_flag);

    // notify parent thread
    osthread->set_state(INITIALIZED);
    sync->notify_all();

    // wait until os::start_thread()
    while (osthread->get_state() == INITIALIZED) {
      sync->wait_without_safepoint_check();
    }
  }

  log_info(os, thread)("Thread is alive (tid: %zu, pthread id: %zu).",
    os::current_thread_id(), (uintx) pthread_self());

  // call one more level start routine
  thread->call_run();

  // Note: at this point the thread object may already have deleted itself.
  // Prevent dereferencing it from here on out.
  thread = nullptr;

  log_info(os, thread)("Thread finished (tid: %zu, pthread id: %zu).",
    os::current_thread_id(), (uintx) pthread_self());

  return 0;
}


////////////////////////////////////////////////////////////////////////////////
// PC sampling (-XX:+UnlockDiagnosticVMOptions -XX:PCSampleFile=FILE)
//
// SpeedShop's pcsamp only sees the DSOs, not JIT-compiled code. sprofil(2) (which it uses)
// takes any address ranges: the kernel adds a clock tick to the bucket of whichever thread's
// pc it interrupts. Here: the code cache (a bucket per 16 bytes), libjvm's text (per 8 bytes),
// every other loaded object's text (per 16 bytes; rescanned after each os::dll_load, so a
// library LWJGL dlopens itself shows up at the next JDK library load) and an overflow bucket for
// the rest. Started when the VM thread is created (the code cache exists by then) or
// PCSampleDelay seconds later, written at exit (atexit) as text; the
// code cache map from DumpPerfMapAtExit (/tmp/perf-<pid>.map) names the compiled code.
// tools/jitprof.py reads both.

// From <sys/profil.h>, which can't be included here: its profil() conflicts with <unistd.h>'s.
struct prof {
  void*          pr_base;     // buffer base
  unsigned       pr_size;     // buffer size (bytes)
  __psunsigned_t pr_off;      // pc offset
  unsigned       pr_scale;    // pc scaling: bucket byte offset = ((pc - pr_off) * pr_scale) >> 16
};
#define PROF_UINT 0x0002      // 32-bit buckets
#define PROF_FAST 0x0004      // PROF_FAST_CNT (10) samples per clock tick
extern "C" int sprofil(struct prof*, int, struct timeval*, unsigned int);

namespace {
struct PCSampleRegion {
  const char* name;      // "codecache", "libjvm" or "dso"
  address base;
  size_t size;
  int bucket_bytes;
  uint32_t* counts;
  uint64_t elf_vaddr;    // the ELF address of base (DSOs), for symbols
  char path[JVM_MAXPATHLEN];
};
}

static const int PCS_MAX_REGIONS = 48;
static PCSampleRegion pcs_regions[PCS_MAX_REGIONS];
static int pcs_nregions = 0;
static uint32_t pcs_overflow[1];
static struct timeval pcs_tick;
static char pcs_file[JVM_MAXPATHLEN];
static bool pcs_started = false;     // the flag was seen (buffers, atexit)
static bool pcs_armed = false;       // sprofil is counting
static double pcs_armed_at = 0;      // os::elapsedTime() when counting began
static pthread_mutex_t pcs_lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t* pcs_buffer(size_t bytes) {
  int fd = ::open("/dev/zero", O_RDWR);
  if (fd < 0) return nullptr;
  void* p = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  ::close(fd);
  return p == MAP_FAILED ? nullptr : (uint32_t*)p;
}

static bool pcs_have_region(address base) {
  for (int i = 0; i < pcs_nregions; i++) {
    if (pcs_regions[i].base == base) return true;
  }
  return false;
}

static void pcs_add_region(const char* name, address base, size_t size, int bucket_bytes,
                           uint64_t elf_vaddr, const char* path) {
  if (pcs_nregions == PCS_MAX_REGIONS || pcs_have_region(base)) return;
  PCSampleRegion* r = &pcs_regions[pcs_nregions];
  r->counts = pcs_buffer(size / bucket_bytes * sizeof(uint32_t));
  if (r->counts == nullptr) {
    log_warning(os)("PCSampleFile: no memory for the buckets of %s", path);
    return;
  }
  r->name = name;
  r->base = base;
  r->size = size;
  r->bucket_bytes = bucket_bytes;
  r->elf_vaddr = elf_vaddr;
  jio_snprintf(r->path, sizeof(r->path), "%s", path);
  pcs_nregions++;
}

// The executable segment of the object that contains addr, from its program headers.
static void pcs_add_object_of(address addr) {
  Dl_info dli;
  if (dladdr(addr, &dli) == 0 || dli.dli_fbase == nullptr) return;
  const Elf64_Ehdr* eh = (const Elf64_Ehdr*)dli.dli_fbase;
  if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_ident[EI_CLASS] != ELFCLASS64) return;
  const Elf64_Phdr* ph = (const Elf64_Phdr*)((const char*)eh + eh->e_phoff);
  uint64_t first = UINT64_MAX;
  for (int i = 0; i < eh->e_phnum; i++) {
    if (ph[i].p_type == PT_LOAD && ph[i].p_vaddr < first) first = ph[i].p_vaddr;
  }
  for (int i = 0; i < eh->e_phnum; i++) {
    if (ph[i].p_type == PT_LOAD && (ph[i].p_flags & PF_X)) {
      address text = (address)dli.dli_fbase + (ph[i].p_vaddr - first);
      bool jvm = strstr(dli.dli_fname, "libjvm") != nullptr;
      pcs_add_region(jvm ? "libjvm" : "dso", text, ph[i].p_memsz, jvm ? 8 : 16, ph[i].p_vaddr,
                     dli.dli_fname);
      return;
    }
  }
}

// Every executable mapping of the process (/proc PIOCMAP) that belongs to a loaded object.
static void pcs_scan_objects() {
  char path[32];
  jio_snprintf(path, sizeof(path), "/proc/%d", (int)getpid());
  int fd = ::open(path, O_RDONLY);
  if (fd < 0) return;
  int n = 0;
  if (::ioctl(fd, PIOCNMAP, &n) == 0 && n > 0) {
    size_t bytes = (size_t)(n + 2) * sizeof(prmap_t);
    prmap_t* map = (prmap_t*)permit_forbidden_function::malloc(bytes);
    if (map != nullptr) {
      memset(map, 0, bytes);
      if (::ioctl(fd, PIOCMAP, map) == 0) {
        for (int i = 0; i <= n && map[i].pr_size != 0; i++) {
          address lo = (address)map[i].pr_vaddr;
          if ((map[i].pr_mflags & MA_EXEC) != 0 && !CodeCache::contains(lo)) {
            pcs_add_object_of(lo);
          }
        }
      }
      permit_forbidden_function::free(map);
    }
  }
  ::close(fd);
}

static void pcs_dump() {
  struct prof off;
  off.pr_base = nullptr; off.pr_size = 0; off.pr_off = 0; off.pr_scale = 0;
  sprofil(&off, 1, nullptr, 0);                  // stop
  FILE* f = ::fopen(pcs_file, "w");
  if (f == nullptr) return;
  ::fprintf(f, "# PCSampleFile (os_irix.cpp): tools/jitprof.py\n");
  ::fprintf(f, "pid %d\n", (int)::getpid());
  ::fprintf(f, "tick_us %ld\n", (long)pcs_tick.tv_usec);
  ::fprintf(f, "window %.1f %.1f\n", pcs_armed_at, os::elapsedTime());
  ::fprintf(f, "overflow %u\n", pcs_overflow[0]);
  for (int i = 0; i < pcs_nregions; i++) {
    PCSampleRegion* r = &pcs_regions[i];
    ::fprintf(f, "region %d %s 0x%lx 0x%lx %d 0x%lx %s\n", i, r->name, (unsigned long)r->base,
              (unsigned long)r->size, r->bucket_bytes, (unsigned long)r->elf_vaddr, r->path);
  }
  for (int i = 0; i < pcs_nregions; i++) {
    PCSampleRegion* r = &pcs_regions[i];
    size_t n = r->size / r->bucket_bytes;
    for (size_t k = 0; k < n; k++) {
      if (r->counts[k] != 0) {
        ::fprintf(f, "%d 0x%lx %u\n", i, (unsigned long)(r->base + k * r->bucket_bytes), r->counts[k]);
      }
    }
  }
  // The machine code of the code-cache blobs with at least 0.1% of the code cache's samples
  // (jitprof.py --annotate disassembles them): "code START HEXBYTES".
  PCSampleRegion* cc = &pcs_regions[0];
  size_t nb = cc->size / cc->bucket_bytes;
  uint64_t total = 0;
  for (size_t k = 0; k < nb; k++) total += cc->counts[k];
  uint64_t threshold = MAX2((uint64_t)2, total / 1000);
  address last_dumped = nullptr;
  for (size_t k = 0; k < nb; k++) {
    if (cc->counts[k] == 0) continue;
    address pc = cc->base + k * cc->bucket_bytes;
    CodeBlob* cb = CodeCache::find_blob(pc);
    if (cb == nullptr || cb->code_begin() == last_dumped) continue;
    uint64_t sum = 0;
    size_t k1 = (size_t)(cb->code_begin() - cc->base) / cc->bucket_bytes;
    size_t k2 = MIN2(nb, (size_t)(cb->code_end() - cc->base) / cc->bucket_bytes + 1);
    for (size_t j = k1; j < k2; j++) sum += cc->counts[j];
    if (sum < threshold || cb->code_size() > 1024 * 1024) continue;
    last_dumped = cb->code_begin();
    ::fprintf(f, "code 0x%lx ", (unsigned long)cb->code_begin());
    for (address a = cb->code_begin(); a < cb->code_end(); a++) ::fprintf(f, "%02x", *a);
    ::fprintf(f, "\n");
  }
  ::fclose(f);
}

// (Re)start sprofil over the regions known now: at the start (or after PCSampleDelay), and
// after each library load (os::dll_load). The buckets keep their counts across restarts.
static void pcs_arm() {
  pthread_mutex_lock(&pcs_lock);
  pcs_scan_objects();
  struct prof pr[PCS_MAX_REGIONS + 1];
  int n = 0;
  for (int i = 0; i < pcs_nregions; i++, n++) {
    PCSampleRegion* r = &pcs_regions[i];
    pr[n].pr_base = r->counts;
    pr[n].pr_size = (unsigned)(r->size / r->bucket_bytes * sizeof(uint32_t));
    pr[n].pr_off = (__psunsigned_t)r->base;
    pr[n].pr_scale = (unsigned)(0x10000 * sizeof(uint32_t) / r->bucket_bytes);
  }
  pr[n].pr_base = pcs_overflow; pr[n].pr_size = sizeof(pcs_overflow);
  pr[n].pr_off = 0; pr[n].pr_scale = 0x0002;     // the overflow bucket: last
  n++;
  // PROF_FAST (1 ms ticks) is opt-in: with it, Minecraft on biggreen twice died with user
  // registers (at, a2, t3) zeroed between two instructions in the interpreter, 36 and 137 s
  // into sampling; without the sampler it never has. Suspected kernel bug, not proven.
  if (sprofil(pr, n, &pcs_tick, PROF_UINT | (PCSampleFast ? PROF_FAST : 0)) != 0) {
    log_warning(os)("PCSampleFile: sprofil failed (%s)", os::strerror(errno));
  } else {
    if (!pcs_armed) pcs_armed_at = os::elapsedTime();
    pcs_armed = true;
    log_info(os)("PCSampleFile %s: %d regions, a sample every %ld us", pcs_file, pcs_nregions,
                 (long)pcs_tick.tv_usec);
  }
  pthread_mutex_unlock(&pcs_lock);
}

static void* pcs_delay_thread(void*) {
  ::sleep((unsigned)PCSampleDelay);
  pcs_arm();
  return nullptr;
}

static void pcs_start() {
  if (PCSampleFile == nullptr || pcs_started) return;
  pcs_started = true;
  if (!Arguments::copy_expand_pid(PCSampleFile, strlen(PCSampleFile), pcs_file, sizeof(pcs_file))) {
    return;
  }
  // The code cache: reserved, not all used; untouched buckets cost no memory.
  pcs_add_region("codecache", CodeCache::low_bound(),
                 pointer_delta(CodeCache::high_bound(), CodeCache::low_bound(), 1), 16, 0, "-");
  pcs_add_object_of(CAST_FROM_FN_PTR(address, pcs_start));      // libjvm first
  ::atexit(pcs_dump);
  if (PCSampleDelay > 0) {
    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &attr, pcs_delay_thread, nullptr);
    pthread_attr_destroy(&attr);
  } else {
    pcs_arm();
  }
}

bool os::create_thread(Thread* thread, ThreadType thr_type,
                       size_t req_stack_size) {
  assert(thread->osthread() == nullptr, "caller responsible");

  if (thr_type == os::vm_thread) {
    pcs_start();                                 // -XX:PCSampleFile (the code cache exists now)
  }

  // Allocate the OSThread object
  OSThread* osthread = new (std::nothrow) OSThread();
  if (osthread == nullptr) {
    return false;
  }

  // Initial state is ALLOCATED but not INITIALIZED
  osthread->set_state(ALLOCATED);

  thread->set_osthread(osthread);

  // init thread attributes
  pthread_attr_t attr;
  int rslt = pthread_attr_init(&attr);
  if (rslt != 0) {
    thread->set_osthread(nullptr);
    delete osthread;
    return false;
  }
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

  // calculate stack size if it's not specified by caller
  size_t stack_size = os::Posix::get_initial_stack_size(thr_type, req_stack_size);
  // libpthread puts stacks up to 320K (with the guard) in the malloc heap, where
  // current_stack_base_and_size cannot find their bounds: ask for more, so the stack
  // is its own mapping with a save area (tools/gate/FINDINGS.md, Stacks).
  const size_t min_own_mapping = 320 * K;
  if (stack_size <= min_own_mapping) {
    stack_size = min_own_mapping + os::vm_page_size();
  }
  int status = pthread_attr_setstacksize(&attr, stack_size);
  assert_status(status == 0, status, "pthread_attr_setstacksize");
  // -XX:+IrixBoundThreads: a Java thread gets its own kernel execution vehicle. libpthread is
  // M:N, and libGL keeps per-thread data in page 0, which rld maps MAP_LOCAL ("should not be
  // used with pthreads", pthreads(5)): after a fork from another thread an unbound thread
  // loses it, and its next GL call faults at 0x1028 (Minecraft 1.5.2's Display.create after
  // LWJGL ran xrandr; tools/gate/glpage.c: 1242 of 2000 probes faulted, bound 0).
  if (IrixBoundThreads && thr_type == os::java_thread) {
    status = pthread_attr_setscope(&attr, PTHREAD_SCOPE_BOUND_NP);
    if (status != 0) {
      log_warning(os, thread)("IrixBoundThreads: pthread_attr_setscope(PTHREAD_SCOPE_BOUND_NP) failed (%s)",
                              os::errno_name(status));
    }
  }

  ThreadState state;

  {
    ResourceMark rm;
    pthread_t tid;
    int ret = 0;
    int trials_remaining = 4;
    useconds_t next_delay = 1000;
    while (true) {
      ret = pthread_create(&tid, &attr, (void* (*)(void*)) thread_native_entry, thread);

      if (ret != EAGAIN) {
        break;
      }

      if (--trials_remaining <= 0) {
        break;
      }

      log_debug(os, thread)("Failed to start native thread (%s), retrying after %dus.", os::errno_name(ret), next_delay);
      ::usleep(next_delay);
      next_delay *= 2;
    }

    char buf[64];
    if (ret == 0) {
      log_info(os, thread)("Thread \"%s\" started (pthread id: %zu, attributes: %s). ",
                           thread->name(), (uintx) tid, os::Posix::describe_pthread_attr(buf, sizeof(buf), &attr));
    } else {
      log_warning(os, thread)("Failed to start thread \"%s\" - pthread_create failed (%s) for attributes: %s.",
                              thread->name(), os::errno_name(ret), os::Posix::describe_pthread_attr(buf, sizeof(buf), &attr));
      // Log some OS information which might explain why creating the thread failed.
      log_info(os, thread)("Number of threads approx. running in the VM: %d", Threads::number_of_threads());
      LogStream st(Log(os, thread)::info());
      os::Posix::print_rlimit_info(&st);
      os::print_memory_info(&st);
    }

    pthread_attr_destroy(&attr);

    if (ret != 0) {
      // Need to clean up stuff we've allocated so far
      thread->set_osthread(nullptr);
      delete osthread;
      return false;
    }

    // Store pthread info into the OSThread
    osthread->set_pthread_id(tid);

    // Wait until child thread is either initialized or aborted
    {
      Monitor* sync_with_child = osthread->startThread_lock();
      MutexLocker ml(sync_with_child, Mutex::_no_safepoint_check_flag);
      while ((state = osthread->get_state()) == ALLOCATED) {
        sync_with_child->wait_without_safepoint_check();
      }
    }
  }

  // The thread is returned suspended (in state INITIALIZED),
  // and is started higher up in the call chain
  assert(state == INITIALIZED, "race condition");
  return true;
}

/////////////////////////////////////////////////////////////////////////////
// attach existing thread

// bootstrap the main thread
bool os::create_main_thread(JavaThread* thread) {
  assert(os::Irix::_main_thread == pthread_self(), "should be called inside main thread");
  return create_attached_thread(thread);
}

bool os::create_attached_thread(JavaThread* thread) {
#ifdef ASSERT
  thread->verify_not_published();
#endif

  // Allocate the OSThread object
  OSThread* osthread = new (std::nothrow) OSThread();

  if (osthread == nullptr) {
    return false;
  }

  osthread->set_thread_id(::pthread_self());

  // Store pthread info into the OSThread
  osthread->set_pthread_id(::pthread_self());

  // initialize floating point control register
  os::Irix::init_thread_fpu_state();

  // Initial thread state is RUNNABLE
  osthread->set_state(RUNNABLE);

  thread->set_osthread(osthread);

  // initialize signal mask for this thread
  // and save the caller's signal mask
  PosixSignals::hotspot_sigmask(thread);

  log_info(os, thread)("Thread attached (tid: %zu, pthread id: %zu"
                       ", stack: " PTR_FORMAT " - " PTR_FORMAT " (%zuK) ).",
                       os::current_thread_id(), (uintx) pthread_self(),
                       p2i(thread->stack_base()), p2i(thread->stack_end()), thread->stack_size() / K);
  return true;
}

void os::pd_start_thread(Thread* thread) {
  OSThread * osthread = thread->osthread();
  assert(osthread->get_state() != INITIALIZED, "just checking");
  Monitor* sync_with_child = osthread->startThread_lock();
  MutexLocker ml(sync_with_child, Mutex::_no_safepoint_check_flag);
  sync_with_child->notify();
}

// Free IRIX resources related to the OSThread
void os::free_thread(OSThread* osthread) {
  assert(osthread != nullptr, "osthread not set");

  // We are told to free resources of the argument thread, but we can only really operate
  // on the current thread. The current thread may be already detached at this point.
  assert(Thread::current_or_null() == nullptr || Thread::current()->osthread() == osthread,
         "os::free_thread but not current thread");

  // Restore caller's signal mask
  sigset_t sigmask = osthread->caller_sigmask();
  pthread_sigmask(SIG_SETMASK, &sigmask, nullptr);

  delete osthread;
}

////////////////////////////////////////////////////////////////////////////////
// time support
double os::elapsedVTime() {
  // better than nothing, but not much
  return elapsedTime();
}

void os::Irix::clock_init() {
  // javaTimeNanos (os_posix.cpp) uses CLOCK_MONOTONIC, which irix_compat.h maps to
  // CLOCK_SGI_CYCLE.
}

intx os::current_thread_id() {
  return (intx)::pthread_self();
}

int os::current_process_id() {
  return (int)(getpid());
}

// This must be hard coded because it's the system's temporary
// directory not the java application's temp directory, ala java.io.tmpdir.
const char* os::get_temp_directory() { return "/tmp"; }

// check if addr is inside libjvm.so
bool os::address_is_in_vm(address addr) {
  static address libjvm_base_addr;
  Dl_info dlinfo;

  if (libjvm_base_addr == nullptr) {
    if (dladdr(CAST_FROM_FN_PTR(void *, os::address_is_in_vm), &dlinfo) != 0) {
      libjvm_base_addr = (address)dlinfo.dli_fbase;
    }
    assert(libjvm_base_addr !=nullptr, "Cannot obtain base address for libjvm");
  }

  if (dladdr((void *)addr, &dlinfo) != 0) {
    if (libjvm_base_addr == (address)dlinfo.dli_fbase) return true;
  }

  return false;
}

void os::prepare_native_symbols() {
}

// IRIX DSOs are linked at a non-zero base (rld moves them if that range is taken),
// and dli_fbase is where the first segment was mapped. The ELF decoder looks
// symbols up by link-time address, so translate.
static address elf_link_base(const char* path) {
  static char cached_path[MAXPATHLEN];
  static address cached_base;
  if (strcmp(path, cached_path) == 0) {
    return cached_base;
  }
  address base = nullptr;
  int fd = ::open(path, O_RDONLY);
  if (fd >= 0) {
    Elf64_Ehdr eh;
    if (::read(fd, &eh, sizeof(eh)) == (ssize_t)sizeof(eh) && eh.e_ident[EI_CLASS] == ELFCLASS64) {
      for (int i = 0; i < eh.e_phnum; i++) {
        Elf64_Phdr ph;
        if (::lseek(fd, eh.e_phoff + (off_t)i * eh.e_phentsize, SEEK_SET) < 0 ||
            ::read(fd, &ph, sizeof(ph)) != (ssize_t)sizeof(ph)) {
          break;
        }
        if (ph.p_type == PT_LOAD) {
          base = (address)(uintptr_t)ph.p_vaddr;
          break;
        }
      }
    }
    ::close(fd);
  }
  strncpy(cached_path, path, sizeof(cached_path) - 1);
  cached_base = base;
  return base;
}

bool os::dll_address_to_function_name(address addr, char *buf,
                                      int buflen, int *offset,
                                      bool demangle) {
  // buf is not optional, but offset is optional
  assert(buf != nullptr, "sanity check");

  Dl_info dlinfo;

  if (dladdr((void*)addr, &dlinfo) != 0) {
    // rld only knows the dynamic symbol table, and nearly everything in libjvm
    // is hidden: try the ELF decoder (the full .symtab) first.
    if (dlinfo.dli_fname != nullptr && dlinfo.dli_fbase != nullptr) {
      address link_addr = elf_link_base(dlinfo.dli_fname) + (addr - (address)dlinfo.dli_fbase);
      if (Decoder::decode(link_addr, buf, buflen, offset, dlinfo.dli_fname, demangle)) {
        return true;
      }
    }
    if (dlinfo.dli_saddr != nullptr && dlinfo.dli_sname != nullptr) {
      if (!(demangle && Decoder::demangle(dlinfo.dli_sname, buf, buflen))) {
        jio_snprintf(buf, buflen, "%s", dlinfo.dli_sname);
      }
      if (offset != nullptr) *offset = addr - (address)dlinfo.dli_saddr;
      return true;
    }
  }
  buf[0] = '\0';
  if (offset != nullptr) *offset = -1;
  return false;
}

bool os::dll_address_to_library_name(address addr, char* buf,
                                     int buflen, int* offset) {
  // buf is not optional, but offset is optional
  assert(buf != nullptr, "sanity check");

  Dl_info dlinfo;

  if (dladdr((void*)addr, &dlinfo) != 0) {
    if (dlinfo.dli_fname != nullptr) {
      jio_snprintf(buf, buflen, "%s", dlinfo.dli_fname);
    }
    if (dlinfo.dli_fbase != nullptr && offset != nullptr) {
      *offset = addr - (address)dlinfo.dli_fbase;
    }
    return true;
  }

  buf[0] = '\0';
  if (offset) *offset = -1;
  return false;
}

// Loads .dll/.so and
// in case of error it checks if .dll/.so was built for the
// same architecture as Hotspot is running on

void *os::Irix::dlopen_helper(const char *filename, int mode, char *ebuf, int ebuflen) {
  void* result = ::dlopen(filename, mode);
  if (result == nullptr) {
    const char* error_report = ::dlerror();
    if (error_report == nullptr) {
      error_report = "dlerror returned no error description";
    }
    if (ebuf != nullptr && ebuflen > 0) {
      ::strncpy(ebuf, error_report, ebuflen-1);
      ebuf[ebuflen-1]='\0';
    }
    Events::log_dll_message(nullptr, "Loading shared library %s failed, %s", filename, error_report);
    log_info(os)("shared library load of %s failed, %s", filename, error_report);
  } else {
    Events::log_dll_message(nullptr, "Loaded shared library %s", filename);
    log_info(os)("shared library load of %s was successful", filename);
  }
  return result;
}

// rld maps a page at address 0 when it loads the OpenGL libraries ("mmap(0, 4096,
// PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_FIXED|MAP_LOCAL, /dev/zero)" then
// syssgi(SGI_TOSSTSAVE)): libGL and libGLcore keep per-thread state there and address it from
// $zero (ld $6, 0x1028($zero): 0x1020-0x17a8, over 7000 places), so the page has to stay.
// With it, loads and stores through null don't fault in the thread that loaded GL
// (tools/gate/FINDINGS.md "Page 0 and the GL libraries"). C2's implicit null checks turn
// ordinary "if (x == null)" tests into faults; one read a klass of 0 from page 0, took a
// class_check trap, and the interpreter then stored through null (Minecraft, 2026-12-04). So
// when page 0 appears: turn ImplicitNullChecks off (C2 then tests explicitly; ciEnv refuses
// to install a compile that started with it on) and deoptimize the C2 code compiled so far.
// The interpreter's and C1's null checks still rely on the fault, but they only fire for real
// NullPointerExceptions: in a thread with page 0 those read 0 / store into it instead.
static bool irix_signals_installed = false;      // SafeFetch needs the VM's SIGSEGV handler

static void irix_check_page_zero(const char* after) {
  if (!irix_signals_installed || !ImplicitNullChecks) {
    return;
  }
  const intptr_t a = (intptr_t)0x5aa5c33c0ff0f00fULL;
  if (SafeFetchN((intptr_t*)nullptr, a) == a && SafeFetchN((intptr_t*)nullptr, ~a) == ~a) {
    return;                                                   // not readable: nothing to do
  }
  Thread* t = Thread::current_or_null();
  if (t != nullptr && t->is_Java_thread() &&
      JavaThread::cast(t)->thread_state() == _thread_in_native) {
    JavaThread* jt = JavaThread::cast(t);
    ThreadInVMfromNative tiv(jt);
    DeoptimizationScope deopt_scope;
    int marked = 0;
    {
      MutexLocker ml(Compile_lock);         // ciEnv::register_method checks the flag under it
      FLAG_SET_ERGO(ImplicitNullChecks, false);
      MutexLocker mu(CodeCache_lock, Mutex::_no_safepoint_check_flag);
      NMethodIterator iter(NMethodIterator::not_unloading);
      while (iter.next()) {
        nmethod* nm = iter.method();
        if (nm->is_compiled_by_c2()) {
          deopt_scope.mark(nm);
          marked++;
        }
      }
    }
    deopt_scope.deoptimize_marked();
    log_info(os)("page 0 is mapped (rld, loading %s: OpenGL's per-thread data): "
                 "ImplicitNullChecks off, %d C2 methods deoptimized", after, marked);
  } else {
    FLAG_SET_ERGO(ImplicitNullChecks, false);
    log_info(os)("page 0 is mapped (rld, loading %s): ImplicitNullChecks off", after);
  }
}

void * os::dll_load(const char *filename, char *ebuf, int ebuflen) {
  if (is_vm_statically_linked()) {
    return os::get_default_process_handle();
  }

  log_info(os)("attempting shared library load of %s", filename);

  // RTLD_GLOBAL: JDK libraries NEED each other by soname (there is no $ORIGIN on IRIX),
  // and rld satisfies a DT_NEEDED with an object that is already loaded.
  void* result = os::Irix::dlopen_helper(filename, RTLD_LAZY | RTLD_GLOBAL, ebuf, ebuflen);
  if (result != nullptr) {
    irix_check_page_zero(filename);
    if (pcs_armed) pcs_arm();                    // -XX:PCSampleFile: sample the new objects too
    return result;
  }

  int diag_msg_max_length = ebuflen - (int)strlen(ebuf);
  char* diag_msg_buf = ebuf + strlen(ebuf);

  if (diag_msg_max_length == 0) {
    // No more space in ebuf for additional diagnostics message
    return nullptr;
  }

  int file_descriptor = ::open(filename, O_RDONLY | O_NONBLOCK);

  if (file_descriptor < 0) {
    // Can't open library, report dlerror() message
    return nullptr;
  }

  Elf64_Ehdr elf_head;
  bool failed_to_read_elf_head =
    (sizeof(elf_head) !=
     (size_t)(::read(file_descriptor, &elf_head, sizeof(elf_head))));

  ::close(file_descriptor);
  if (failed_to_read_elf_head) {
    // file i/o error - report dlerror() msg
    return nullptr;
  }

  // This VM is N64: 64-bit big-endian MIPS.
  if (elf_head.e_ident[EI_DATA] != ELFDATA2MSB) {
    ::snprintf(diag_msg_buf, diag_msg_max_length-1, " (Possible cause: endianness mismatch)");
  } else if (elf_head.e_ident[EI_CLASS] != ELFCLASS64) {
    ::snprintf(diag_msg_buf, diag_msg_max_length-1,
               " (Possible cause: can't load a 32-bit (o32/n32) .so in a 64-bit (N64) VM)");
  } else if (elf_head.e_machine != EM_MIPS) {
    ::snprintf(diag_msg_buf, diag_msg_max_length-1,
               " (Possible cause: can't load this .so (machine code=0x%x) on a MIPS platform)",
               elf_head.e_machine);
  }
  return nullptr;
}

static int _print_dll_info_cb(const char * name, address base_address,
                              address top_address, void * param) {
  outputStream * out = (outputStream *) param;
  out->print_cr(INTPTR_FORMAT " \t%s", (intptr_t)base_address, name);
  return 0;
}

void os::print_dll_info(outputStream *st) {
  st->print_cr("Dynamic libraries:");
  if (get_loaded_modules_info(_print_dll_info_cb, (void *)st)) {
    st->print_cr("Error: Cannot print dynamic libraries.");
  }
}

// rld defines it (libc.so.1 has it undefined); weak so ld accepts the reference.
extern "C" void* _rld_new_interface(Elf64_Word operation, ...) __attribute__((weak));
#ifndef _RLD_FIRST_PATHNAME
#define _RLD_FIRST_PATHNAME 1
#define _RLD_NEXT_PATHNAME  2
#endif

int os::get_loaded_modules_info(os::LoadedModulesCallbackFunc callback, void *param) {
  // rld's object list gives the names only. A base address is not available,
  // so report the names with a null base.
  if (_rld_new_interface == nullptr) {
    return 1;
  }
  for (char* p = (char*)_rld_new_interface(_RLD_FIRST_PATHNAME); p != nullptr;
       p = (char*)_rld_new_interface(_RLD_NEXT_PATHNAME)) {
    if (callback(p, nullptr, nullptr, param) != 0) {
      return 1;
    }
  }
  return 0;
}

void os::get_summary_os_info(char* buf, size_t buflen) {
  struct utsname name;
  if (uname(&name) == 0) {
    snprintf(buf, buflen, "%s %s %s", name.sysname, name.release, name.version);
  } else {
    snprintf(buf, buflen, "IRIX");
  }
}

void os::print_os_info_brief(outputStream* st) {
  os::Posix::print_uname_info(st);
}

void os::print_os_info(outputStream* st) {
  st->print_cr("OS:");

  os::Posix::print_uname_info(st);

  os::Irix::print_uptime_info(st);

  os::Posix::print_rlimit_info(st);

  os::Posix::print_load_average(st);

  VM_Version::print_platform_virtualization_info(st);
}

void os::pd_print_cpu_info(outputStream* st, char* buf, size_t buflen) {
}

void os::get_summary_cpu_info(char* buf, size_t buflen) {
  struct utsname name;
  const char* machine = (uname(&name) == 0) ? name.machine : "";
  snprintf(buf, buflen, "MIPS %s, %d processor%s", machine, os::processor_count(),
           os::processor_count() == 1 ? "" : "s");
}

void os::print_memory_info(outputStream* st) {
  st->print("Memory:");
  st->print(" %zuk page", os::vm_page_size()>>10);

  st->print(", physical " UINT64_FORMAT "k",
            os::physical_memory() >> 10);
  st->print("(" UINT64_FORMAT "k free)",
            os::available_memory() >> 10);
  st->cr();
}

static char saved_jvm_path[MAXPATHLEN] = {0};

// Find the full path to the current module, libjvm
void os::jvm_path(char *buf, jint buflen) {
  // Error checking.
  if (buflen < MAXPATHLEN) {
    assert(false, "must use a large-enough buffer");
    buf[0] = '\0';
    return;
  }
  // Lazy resolve the path to current module.
  if (saved_jvm_path[0] != 0) {
    strcpy(buf, saved_jvm_path);
    return;
  }

  char dli_fname[MAXPATHLEN];
  dli_fname[0] = '\0';
  bool ret = dll_address_to_library_name(
                                         CAST_FROM_FN_PTR(address, os::jvm_path),
                                         dli_fname, sizeof(dli_fname), nullptr);
  assert(ret, "cannot locate libjvm");
  char *rp = nullptr;
  if (ret && dli_fname[0] != '\0') {
    rp = os::realpath(dli_fname, buf, buflen);
  }
  if (rp == nullptr) {
    return;
  }

  // If executing unit tests we require JAVA_HOME to point to the real JDK.
  if (Arguments::executing_unit_tests()) {
    // Look for JAVA_HOME in the environment.
    char* java_home_var = ::getenv("JAVA_HOME");
    if (java_home_var != nullptr && java_home_var[0] != 0) {

      // Check the current module name "libjvm"
      const char* p = strrchr(buf, '/');
      assert(strstr(p, "/libjvm") == p, "invalid library name");

      stringStream ss(buf, buflen);
      rp = os::realpath(java_home_var, buf, buflen);
      if (rp == nullptr) {
        return;
      }

      assert((int)strlen(buf) < buflen, "Ran out of buffer space");
      // Add the appropriate library and JVM variant subdirs
      ss.print("%s/lib/%s", buf, Abstract_VM_Version::vm_variant());

      if (0 != access(buf, F_OK)) {
        ss.reset();
        ss.print("%s/lib", buf);
      }

      // If the path exists within JAVA_HOME, add the JVM library name
      // to complete the path to JVM being overridden.  Otherwise fallback
      // to the path to the current library.
      if (0 == access(buf, F_OK)) {
        // Use current module name "libjvm"
        ss.print("/libjvm%s", JNI_LIB_SUFFIX);
        assert(strcmp(buf + strlen(buf) - strlen(JNI_LIB_SUFFIX), JNI_LIB_SUFFIX) == 0,
               "buf has been truncated");
      } else {
        // Fall back to path of current library
        rp = os::realpath(dli_fname, buf, buflen);
        if (rp == nullptr) {
          return;
        }
      }
    }
  }

  strncpy(saved_jvm_path, buf, MAXPATHLEN);
  saved_jvm_path[MAXPATHLEN - 1] = '\0';
}

////////////////////////////////////////////////////////////////////////////////
// Virtual Memory
//
// IRIX has no MAP_ANONYMOUS and no MAP_NORESERVE: anonymous memory is a private
// mapping of /dev/zero, and MAP_AUTORESRV reserves swap on demand. Reservations
// count against RLIMIT_VMEM (RLIMIT_AS), 2 GB by default.

static char* zero_mmap(char* addr, size_t size, int prot, int flags) {
  // A MAP_FIXED mapping this low would cover page 0, which implicit null checks need unmapped
  // (a null store then succeeds silently). Seen once in Minecraft on biggreen (2026-12-03).
  if ((flags & MAP_FIXED) != 0 && (uintptr_t)addr < 0x100000) {
    fatal("zero_mmap: MAP_FIXED at " PTR_FORMAT " (size %zu, prot %d)", p2i(addr), size, prot);
  }
  return (char*)::mmap(addr, size, prot, MAP_PRIVATE | flags, os::Irix::dev_zero_fd(), 0);
}

static void warn_fail_commit_memory(char* addr, size_t size, bool exec,
                                    int err) {
  warning("INFO: os::commit_memory(" INTPTR_FORMAT ", %zu"
          ", %d) failed; error='%s' (errno=%d)", (intptr_t)addr, size, exec,
           os::errno_name(err), err);
}

bool os::pd_commit_memory(char* addr, size_t size, bool exec) {
  int prot = exec ? PROT_READ|PROT_WRITE|PROT_EXEC : PROT_READ|PROT_WRITE;
  char* res = zero_mmap(addr, size, prot, MAP_FIXED);
  if (res != (char*)MAP_FAILED) {
    return true;
  } else {
    ErrnoPreserver ep;
    log_trace(os, map)("mmap failed: " RANGEFMT " errno=(%s)",
                       RANGEFMTARGS(addr, size),
                       os::strerror(ep.saved_errno()));
  }

  // Warn about any commit errors we see in non-product builds just
  // in case mmap() doesn't work as described on the man page.
  NOT_PRODUCT(warn_fail_commit_memory(addr, size, exec, errno);)

  return false;
}

bool os::pd_commit_memory(char* addr, size_t size, size_t alignment_hint,
                          bool exec) {
  // alignment_hint is ignored on this OS
  return pd_commit_memory(addr, size, exec);
}

void os::pd_commit_memory_or_exit(char* addr, size_t size, bool exec,
                                  const char* mesg) {
  assert(mesg != nullptr, "mesg must be specified");
  if (!pd_commit_memory(addr, size, exec)) {
    // add extra info in product mode for vm_exit_out_of_memory():
    PRODUCT_ONLY(warn_fail_commit_memory(addr, size, exec, errno);)
    vm_exit_out_of_memory(size, OOM_MMAP_ERROR, "%s", mesg);
  }
}

void os::pd_commit_memory_or_exit(char* addr, size_t size,
                                  size_t alignment_hint, bool exec,
                                  const char* mesg) {
  // alignment_hint is ignored on this OS
  pd_commit_memory_or_exit(addr, size, exec, mesg);
}

void os::pd_realign_memory(char *addr, size_t bytes, size_t alignment_hint) {
}

void os::pd_disclaim_memory(char *addr, size_t bytes) {
  // madvise(MADV_DONTNEED) succeeds but keeps the data (FINDINGS.md). Replace the
  // pages with fresh zero pages instead; they stay committed.
  zero_mmap(addr, bytes, PROT_READ|PROT_WRITE, MAP_FIXED);
}

size_t os::pd_pretouch_memory(void* first, void* last, size_t page_size) {
  return page_size;
}

void os::numa_make_global(char *addr, size_t bytes) {
}

void os::numa_make_local(char *addr, size_t bytes, int lgrp_hint) {
}

bool os::numa_topology_changed()   { return false; }

size_t os::numa_get_groups_num() {
  return 1;
}

int os::numa_get_group_id() {
  return 0;
}

size_t os::numa_get_leaf_groups(uint *ids, size_t size) {
  if (size > 0) {
    ids[0] = 0;
    return 1;
  }
  return 0;
}

int os::numa_get_group_id_for_address(const void* address) {
  return 0;
}

bool os::numa_get_group_ids_for_range(const void** addresses, int* lgrp_ids, size_t count) {
  return false;
}

bool os::pd_uncommit_memory(char* addr, size_t size, bool exec) {
  char* res = zero_mmap(addr, size, PROT_NONE, MAP_FIXED | MAP_AUTORESRV);
  if (res == (char*)MAP_FAILED) {
    ErrnoPreserver ep;
    log_trace(os, map)("mmap failed: " RANGEFMT " errno=(%s)",
                       RANGEFMTARGS(addr, size),
                       os::strerror(ep.saved_errno()));
    return false;
  }
  return true;
}

bool os::pd_create_stack_guard_pages(char* addr, size_t size) {
  return os::commit_memory(addr, size, !ExecMem);
}

// If this is a growable mapping, remove the guard pages entirely by
// munmap()ping them.  If not, just call uncommit_memory().
bool os::remove_stack_guard_pages(char* addr, size_t size) {
  return os::uncommit_memory(addr, size);
}

// 'requested_addr' is only treated as a hint, the return value may or
// may not start from the requested address. Unlike mmap(), this
// function returns null to indicate failure.
static char* anon_mmap(char* requested_addr, size_t bytes, bool exec) {
  // MAP_FIXED is intentionally left out, to leave existing mappings intact.
  // Map reserved/uncommitted pages PROT_NONE so we fail early if we
  // touch an uncommitted page. Otherwise, the read/write might
  // succeed if we have enough swap space to back the physical page.
  char* addr = zero_mmap(requested_addr, bytes, PROT_NONE, MAP_AUTORESRV);
  if (addr == (char*)MAP_FAILED) {
    ErrnoPreserver ep;
    log_trace(os, map)("mmap failed: " RANGEFMT " errno=(%s)",
                       RANGEFMTARGS(requested_addr, bytes),
                       os::strerror(ep.saved_errno()));
    return nullptr;
  }
  return addr;
}

static int anon_munmap(char * addr, size_t size) {
  if (::munmap(addr, size) == 0) {
    return 1;
  } else {
    ErrnoPreserver ep;
    log_trace(os, map)("munmap failed: " RANGEFMT " errno=(%s)",
                       RANGEFMTARGS(addr, size),
                       os::strerror(ep.saved_errno()));
    return 0;
  }
}

char* os::pd_reserve_memory(size_t bytes, bool exec) {
  return anon_mmap(nullptr /* addr */, bytes, exec);
}

bool os::pd_release_memory(char* addr, size_t size) {
  return anon_munmap(addr, size);
}

static bool irix_mprotect(char* addr, size_t size, int prot) {
  // mprotect wants the address argument to be page aligned.
  char* bottom = (char*)align_down((intptr_t)addr, os::vm_page_size());

  // According to SUSv3, mprotect() should only be used with mappings
  // established by mmap(), and mmap() always maps whole pages. Unaligned
  // 'addr' likely indicates problem in the VM (e.g. trying to change
  // protection of malloc'ed or statically allocated memory). Check the
  // caller if you hit this assert.
  assert(addr == bottom, "sanity check");

  size = align_up(pointer_delta(addr, bottom, 1) + size, os::vm_page_size());
  Events::log_memprotect(nullptr, "Protecting memory [" INTPTR_FORMAT "," INTPTR_FORMAT "] with protection modes %x", p2i(bottom), p2i(bottom+size), prot);
  return ::mprotect(bottom, size, prot) == 0;
}

// Set protections specified
bool os::protect_memory(char* addr, size_t bytes, ProtType prot,
                        bool is_committed) {
  unsigned int p = 0;
  switch (prot) {
  case MEM_PROT_NONE: p = PROT_NONE; break;
  case MEM_PROT_READ: p = PROT_READ; break;
  case MEM_PROT_RW:   p = PROT_READ|PROT_WRITE; break;
  case MEM_PROT_RWX:  p = PROT_READ|PROT_WRITE|PROT_EXEC; break;
  default:
    ShouldNotReachHere();
  }
  // is_committed is unused.
  return irix_mprotect(addr, bytes, p);
}

bool os::guard_memory(char* addr, size_t size) {
  return irix_mprotect(addr, size, PROT_NONE);
}

bool os::unguard_memory(char* addr, size_t size) {
  return irix_mprotect(addr, size, PROT_READ|PROT_WRITE);
}

// Large page support

static size_t _large_page_size = 0;

void os::large_page_init() {
}

char* os::pd_reserve_memory_special(size_t bytes, size_t alignment, size_t page_size, char* req_addr, bool exec) {
  fatal("os::reserve_memory_special should not be called on IRIX.");
  return nullptr;
}

bool os::pd_release_memory_special(char* base, size_t bytes) {
  fatal("os::release_memory_special should not be called on IRIX.");
  return false;
}

size_t os::large_page_size() {
  return _large_page_size;
}

bool os::can_commit_large_page_memory() {
  // Does not matter, we do not support huge pages.
  return false;
}

char* os::pd_attempt_map_memory_to_file_at(char* requested_addr, size_t bytes, int file_desc) {
  assert(file_desc >= 0, "file_desc is not valid");
  char* result = pd_attempt_reserve_memory_at(requested_addr, bytes, !ExecMem);
  if (result != nullptr) {
    if (replace_existing_mapping_with_file_mapping(result, bytes, file_desc) == nullptr) {
      vm_exit_during_initialization(err_msg("Error in mapping Java heap at the given filesystem directory"));
    }
  }
  return result;
}

// Reserve memory at an arbitrary address, only if that area is
// available (and not reserved for something else).

char* os::pd_attempt_reserve_memory_at(char* requested_addr, size_t bytes, bool exec) {
  // Assert only that the size is a multiple of the page size, since
  // that's all that mmap requires, and since that's all we really know
  // about at this low abstraction level.  If we need higher alignment,
  // we can either pass an alignment to this method or verify alignment
  // in one of the methods further up the call chain.  See bug 5044738.
  assert(bytes % os::vm_page_size() == 0, "reserving unexpected size block");

  // mmap allows caller to pass an address as hint; give it a try first,
  // if kernel honors the hint then we can return immediately.
  char * addr = anon_mmap(requested_addr, bytes, exec);
  if (addr == requested_addr) {
    return requested_addr;
  }

  if (addr != nullptr) {
    // mmap() is successful but it fails to reserve at the requested address
    anon_munmap(addr, bytes);
  }

  return nullptr;
}

// IRIX malloc grows only with sbrk (no mmap fallback), from just above the executable's data
// (0x10010000 for an N64 java). A mapping right above the break caps the native heap: the
// compressed class space, reserved at the lowest free address from here up, landed at
// 0x11000000 and left malloc 16MB, so a large C1/C2 compile failed in Chunk::new. Unhinted
// mmaps go below 0x10000000 or far above 4GB, so only the VM's own low reservations get in
// the way: start those 512MB above the break. (NMT's pointer lookup in hs_err skips
// addresses below this, which now includes the malloc heap.)
size_t os::vm_min_address() {
  static size_t min = 0;
  if (min == 0) {
    size_t brk = (size_t)(uintptr_t)::sbrk(0);
    min = align_up(MAX2(brk, _vm_min_address_default) + 512 * M, os::vm_allocation_granularity());
  }
  return min;
}

////////////////////////////////////////////////////////////////////////////////
// thread priority support
//
// Not supported: IRIX pthreads run on a pool of kernel execution vehicles, and
// there is no per-thread nice value. ThreadPriorityPolicy=1 is ignored.

int os::java_to_os_priority[CriticalPriority + 1] = {
  19,              // 0 Entry should never be used

   0,              // 1 MinPriority
   3,              // 2
   6,              // 3

  10,              // 4
  15,              // 5 NormPriority
  18,              // 6

  21,              // 7
  25,              // 8
  28,              // 9 NearMaxPriority

  31,              // 10 MaxPriority

  31               // 11 CriticalPriority
};

static int prio_init() {
  if (UseCriticalJavaThreadPriority) {
    os::java_to_os_priority[MaxPriority] = os::java_to_os_priority[CriticalPriority];
  }
  return 0;
}

OSReturn os::set_native_priority(Thread* thread, int newpri) {
  return OS_OK;
}

OSReturn os::get_native_priority(const Thread* const thread, int *priority_ptr) {
  *priority_ptr = java_to_os_priority[NormPriority];
  return OS_OK;
}

extern void report_error(char* file_name, int line_no, char* title,
                         char* format, ...);

// this is called _before_ the most of global arguments have been parsed
void os::init(void) {
  size_t page_size = (size_t)getpagesize();
  OSInfo::set_vm_page_size(page_size);
  OSInfo::set_vm_allocation_granularity(page_size);
  if (os::vm_page_size() == 0) {
    fatal("os_irix.cpp: os::init: getpagesize() failed (%s)", os::strerror(errno));
  }
  _page_sizes.add(os::vm_page_size());

  Irix::initialize_system_info();

  // IRIX libpthread is M:N (eoe/lib/libpthread/src/vp.c): it starts with one kernel execution
  // vehicle ("VP") and adds more only when its sampling sees a long ready queue, and threads
  // sharing a VP switch late. A busy Java thread then kept the compiler threads off the CPU for
  // seconds to minutes: hot loops stayed interpreted (LongAdderDemo -shortrun: 21 s, 183 s
  // under jtreg; 1.2 s with 4 VPs). A fixed concurrency gives the threads kernel entities that
  // the IRIX scheduler preempts. PT_ITC, libpthread's own setting, takes precedence.
  // tools/gate/FINDINGS.md "libpthread scheduling".
  if (::getenv("PT_ITC") == nullptr) {
    ::pthread_setconcurrency(MAX2(4, 2 * processor_count()));
  }

  // _main_thread points to the thread that created/loaded the JVM.
  Irix::_main_thread = pthread_self();

  Irix::clock_init();

  // Open /dev/zero now, before anything needs anonymous memory.
  Irix::dev_zero_fd();

  os::Posix::init();
}

// To install functions for atexit system call
extern "C" {
  static void perfMemory_exit_helper() {
    perfMemory_exit();
  }
}

// this is called _after_ the global arguments have been parsed
// -XX:IrixPageSize: large pages, as dplace(1) -data_pagesize/-stack_pagesize does (dplace
// itself can't run the launcher: its libdplace needs MIPSpro's _fdata/_edata). Set as the
// default policy for data and stack memory before the heap and code cache are reserved; the
// kernel falls back to 16 KB pages when no large page is free. With 16 KB pages the R12000's
// 64-entry TLB (two pages each) covers 2 MB: Minecraft spent ~16% of its cycles in TLB misses.
static void irix_set_page_size() {
  if (IrixPageSize == 0 || IrixPageSize == os::vm_page_size()) {
    return;
  }
  policy_set_t ps;
  pm_filldefault(&ps);
  ps.page_size = IrixPageSize;
  pmo_handle_t pm = pm_create(&ps);
  if (pm < 0) {
    warning("IrixPageSize=%zu: pm_create failed (%s)", (size_t)IrixPageSize, os::strerror(errno));
    return;
  }
  if (pm_setdefault(pm, MEM_DATA) < 0 || pm_setdefault(pm, MEM_STACK) < 0) {
    warning("IrixPageSize=%zu: pm_setdefault failed (%s)", (size_t)IrixPageSize, os::strerror(errno));
    return;
  }
  log_info(os)("IrixPageSize: %zuK pages for new data and stack mappings", (size_t)IrixPageSize / K);
}

jint os::init_2(void) {
  // The thread that creates the VM (the launcher's main thread) also needs gradual
  // underflow (os_irix_<cpu>.cpp).
  os::Irix::init_thread_fpu_state();


  // This could be set after os::Posix::init() but all platforms
  // have to set it the same so we have to mirror Solaris.
  DEBUG_ONLY(os::set_mutex_init_done();)

  os::Posix::init_2();

  if (PosixSignals::init() == JNI_ERR) {
    return JNI_ERR;
  }
  irix_signals_installed = true;
  irix_set_page_size();
  irix_check_page_zero("the launcher's libraries");

  // Check and sets minimum stack sizes against command line options
  if (set_minimum_stack_sizes() == JNI_ERR) {
    return JNI_ERR;
  }

  if (PCSampleFile != nullptr && FLAG_IS_DEFAULT(DumpPerfMapAtExit)) {
    FLAG_SET_DEFAULT(DumpPerfMapAtExit, true);   // names the sampled code
  }
  if (DumpPerfMapAtExit && FLAG_IS_DEFAULT(UseCodeCacheFlushing)) {
    // Keep every nmethod, so the map written at exit covers all of them (as on Linux).
    FLAG_SET_DEFAULT(UseCodeCacheFlushing, false);
  }

  // Not supported.
  FLAG_SET_ERGO(UseNUMA, false);
  FLAG_SET_ERGO(UseNUMAInterleaving, false);

  if (MaxFDLimit) {
    // set the number of file descriptors to max. print out error
    // if getrlimit/setrlimit fails but continue regardless.
    struct rlimit nbr_files;
    int status = getrlimit(RLIMIT_NOFILE, &nbr_files);
    if (status != 0) {
      log_info(os)("os::init_2 getrlimit failed: %s", os::strerror(errno));
    } else {
      nbr_files.rlim_cur = nbr_files.rlim_max;
      status = setrlimit(RLIMIT_NOFILE, &nbr_files);
      if (status != 0) {
        log_info(os)("os::init_2 setrlimit failed: %s", os::strerror(errno));
      }
    }
  }

  // at-exit methods are called in the reverse order of their registration.
  // atexit functions are called on return from main or as a result of a
  // call to exit(3C). There can be only 32 of these functions registered
  // and atexit() does not set errno.

  if (PerfAllowAtExitRegistration) {
    // only register atexit functions if PerfAllowAtExitRegistration is set.
    // atexit functions can be delayed until process exit time, which
    // can be problematic for embedded VM situations. Embedded VMs should
    // call DestroyJavaVM() to assure that VM resources are released.

    // note: perfMemory_exit_helper atexit function may be removed in
    // the future if the appropriate cleanup code can be added to the
    // VM_Exit VMOperation's doit method.
    if (atexit(perfMemory_exit_helper) != 0) {
      warning("os::init_2 atexit(perfMemory_exit_helper) failed");
    }
  }

  // initialize thread priority policy
  prio_init();

  return JNI_OK;
}

int os::active_processor_count() {
  // User has overridden the number of active processors
  if (ActiveProcessorCount > 0) {
    log_trace(os)("active_processor_count: "
                  "active processor count set by user : %d",
                  ActiveProcessorCount);
    return ActiveProcessorCount;
  }

  int n = (int)sysmp(MP_NAPROCS);
  return n >= 1 ? n : _processor_count;
}

uint os::processor_id() {
  // Returning 0 is safe, since there is always at least one processor.
  return 0;
}

void os::set_native_thread_name(const char *name) {
}

////////////////////////////////////////////////////////////////////////////////
// debug support

bool os::find(address addr, outputStream* st) {
  Dl_info dlinfo;
  memset(&dlinfo, 0, sizeof(dlinfo));
  if (dladdr(addr, &dlinfo) != 0) {
    st->print(INTPTR_FORMAT ": ", (intptr_t)addr);
    char buf[256];
    int offset;
    if (os::dll_address_to_function_name(addr, buf, sizeof(buf), &offset, true)) {
      st->print("%s+%#x", buf, (uint)offset);
    } else if (dlinfo.dli_fbase != nullptr) {
      st->print("<offset %#x>", (uint)((uintptr_t)addr - (uintptr_t)dlinfo.dli_fbase));
    } else {
      st->print("<absolute address>");
    }
    if (dlinfo.dli_fname != nullptr) {
      st->print(" in %s", dlinfo.dli_fname);
    }
    if (dlinfo.dli_fbase != nullptr) {
      st->print(" at " INTPTR_FORMAT, (intptr_t)dlinfo.dli_fbase);
    }
    st->cr();
    return true;
  }
  return false;
}

////////////////////////////////////////////////////////////////////////////////
// misc

// This does not do anything on IRIX. This is basically a hook for being
// able to use structured exception handling (thread-local exception filters)
// on, e.g., Win32.
void os::os_exception_wrapper(java_call_t f, JavaValue* value,
                              const methodHandle& method, JavaCallArguments* args,
                              JavaThread* thread) {
  f(value, method, args, thread);
}

static inline struct timespec get_mtime(const char* filename) {
  struct stat st;
  int ret = os::stat(filename, &st);
  assert(ret == 0, "failed to stat() file '%s': %s", filename, os::strerror(errno));
  struct timespec ts;
  ts.tv_sec = st.st_mtim.tv_sec;
  ts.tv_nsec = st.st_mtim.tv_nsec;
  return ts;
}

int os::compare_file_modified_times(const char* file1, const char* file2) {
  struct timespec filetime1 = get_mtime(file1);
  struct timespec filetime2 = get_mtime(file2);
  int diff = primitive_compare(filetime1.tv_sec, filetime2.tv_sec);
  if (diff == 0) {
    diff = primitive_compare(filetime1.tv_nsec, filetime2.tv_nsec);
  }
  return diff;
}

// This code originates from JDK's sysOpen and open64_w
// from src/solaris/hpi/src/system_md.c

int os::open(const char *path, int oflag, int mode) {
  if (strlen(path) > MAX_PATH - 1) {
    errno = ENAMETOOLONG;
    return -1;
  }

  // All file descriptors that are opened in the JVM and not
  // specifically destined for a subprocess should have the
  // close-on-exec flag set. IRIX has no O_CLOEXEC: set it with fcntl.
  int fd = ::open(path, oflag, mode);
  if (fd == -1) return -1;

  // If the open succeeded, the file might still be a directory
  {
    struct stat buf;
    int ret = ::fstat(fd, &buf);
    int st_mode = buf.st_mode;

    if (ret != -1) {
      if ((st_mode & S_IFMT) == S_IFDIR) {
        errno = EISDIR;
        ::close(fd);
        return -1;
      }
    } else {
      ::close(fd);
      return -1;
    }
  }

  int flags = ::fcntl(fd, F_GETFD);
  if (flags != -1) {
    ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
  }

  return fd;
}

// current_thread_cpu_time(bool) and thread_cpu_time(Thread*, bool)
// are used by JVM M&M and JVMTI to get user+sys or user CPU time
// of a thread. IRIX has no per-pthread CPU clock.

jlong os::current_thread_cpu_time() {
  return -1;
}

jlong os::thread_cpu_time(Thread* thread) {
  return -1;
}

jlong os::current_thread_cpu_time(bool user_sys_cpu_time) {
  return -1;
}

jlong os::thread_cpu_time(Thread *thread, bool user_sys_cpu_time) {
  return -1;
}

void os::current_thread_cpu_time_info(jvmtiTimerInfo *info_ptr) {
  info_ptr->max_value = all_bits_jlong;    // will not wrap in less than 64 bits
  info_ptr->may_skip_backward = false;     // elapsed time not wall time
  info_ptr->may_skip_forward = false;      // elapsed time not wall time
  info_ptr->kind = JVMTI_TIMER_TOTAL_CPU;  // user+system time is returned
}

void os::thread_cpu_time_info(jvmtiTimerInfo *info_ptr) {
  info_ptr->max_value = all_bits_jlong;    // will not wrap in less than 64 bits
  info_ptr->may_skip_backward = false;     // elapsed time not wall time
  info_ptr->may_skip_forward = false;      // elapsed time not wall time
  info_ptr->kind = JVMTI_TIMER_TOTAL_CPU;  // user+system time is returned
}

bool os::is_thread_cpu_time_supported() {
  return false;
}

// System loadavg support.  Returns -1 if load average cannot be obtained.
int os::loadavg(double loadavg[], int nelem) {
  return ::getloadavg(loadavg, nelem);
}

// IRIX writes "core" into the current directory.
int os::get_core_path(char* buffer, size_t bufferSize) {
  const char* p = get_current_directory(buffer, bufferSize);
  if (p == nullptr) {
    assert(p != nullptr, "failed to get current directory");
    return 0;
  }
  const size_t len = strlen(buffer);
  int n = jio_snprintf(buffer + len, bufferSize - len, "/core");
  if (n < 0) {
    return 0;
  }
  return MIN2((int)(len + n), (int)bufferSize);
}

bool os::supports_map_sync() {
  return false;
}

bool os::start_debugging(char *buf, int buflen) {
  int len = (int)strlen(buf);
  char *p = &buf[len];

  jio_snprintf(p, buflen-len,
             "\n\n"
             "Do you want to debug the problem?\n\n"
             "There is no dbx/cvd on this system; process %d, thread %zd (" INTPTR_FORMAT ")\n"
             "is stopped. Press RETURN to abort...",
             os::current_process_id(),
             os::current_thread_id(), os::current_thread_id());

  os::message_box("Unexpected Error", buf);
  return false;
}

void os::print_memory_mappings(char* addr, size_t bytes, outputStream* st) {}

bool os::pd_dll_unload(void* libhandle, char* ebuf, int ebuflen) {

  if (ebuf && ebuflen > 0) {
    ebuf[0] = '\0';
    ebuf[ebuflen - 1] = '\0';
  }

  bool res = (0 == ::dlclose(libhandle));
  if (!res) {
    // error analysis when dlopen fails
    const char* error_report = ::dlerror();
    if (error_report == nullptr) {
      error_report = "dlerror returned no error description";
    }
    if (ebuf != nullptr && ebuflen > 0) {
      snprintf(ebuf, ebuflen - 1, "%s", error_report);
    }
  }

  return res;
} // end: os::pd_dll_unload()
