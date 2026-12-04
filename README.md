# OpenJDK 25 for IRIX 6.5 on MIPS

This branch ports OpenJDK 25 (`jdk-25-ga`) to SGI IRIX 6.5 on 64-bit MIPS: big-endian, the N64
ABI, MIPS IV. Every commit on top of `jdk-25-ga` is one self-contained change, prefixed `IRIX:`
(the OS port: build system, libraries, HotSpot's `os/irix`) or `mips:` (the CPU backend).

## What works

| JVM variant | What it is | State |
|---|---|---|
| `server` | Template interpreter, C1 and C2, tiered | Working. `java -version` takes about 1 s on a 300 MHz Octane with a CDS archive |
| `client` | Template interpreter and C1 | Working |
| `core` | Template interpreter only, no JIT | Working (tested on the emulator only) |
| `zero` | HotSpot's portable C++ interpreter | Working, much slower than the JIT variants |

The MIPS HotSpot backend is in `src/hotspot/cpu/mips/` (its layout and C2's `mips.ad` started from
the RISC-V port) and `src/hotspot/os_cpu/irix_mips/`; the OS port is `src/hotspot/os/irix/`,
`src/hotspot/os_cpu/irix_zero/` and the `irix/` directories under `src/java.base`,
`src/java.desktop`, `src/jdk.attach` and `src/jdk.management`. C2 has the string intrinsics
(compare, equals, indexOf, array equals, hash code, Latin-1 compress/inflate, ISO-8859-1 and
ASCII encoding) and assembly arraycopy stubs.

Programs run beyond the jtreg tests: javac, and Minecraft (Beta 1.7.3 and 1.5.2) with
LWJGL 2 and OpenAL on the Octane's IMPACT graphics.

Limitations:

- **Garbage collectors:** Serial, Parallel and Epsilon only. G1, ZGC and Shenandoah need MIPS
  barrier code that has not been written; disable them at configure time (below). Zero builds
  all of them.
- **Virtual threads** run, but each is bound to a platform thread: there are no MIPS
  continuations (`VMContinuations` is false).
- **`java.lang.foreign`** works through the libffi-based fallback linker (downcalls and upcalls).
  There is no native N64 downcall ABI.
- **Address space:** IRIX caps a process at 2 GB of address space by default (`rlimit_vmem`,
  which counts reservations), so `-Xmx2g` and up fail to reserve the heap. Raise
  `rlimit_vmem_cur` and `rlimit_vmem_max` with `systune` if you need more.
- **No JFR, no DTrace, no Serviceability Agent** (`jhsdb`), **no JVMCI**, and no native debug
  symbols (binutils 2.20 can't read GCC 15's DWARF 5).
- **Headless only**: AWT, Swing and Java2D work for off-screen rendering and fonts (IRIX's
  Type 1 fonts through `fontconfig.properties`), not on screen.
- **Not implemented** (they throw `UnsupportedOperationException` or report "unavailable"):
  thread CPU time (IRIX's libpthread is M:N, so a Java thread has no kernel thread of its own),
  source-specific multicast, IPv6 interface enumeration, MAC addresses,
  `MappedByteBuffer.isLoaded`, `javax.sound`, SCTP.
- **The attach listener** (`jcmd`, `jstack`) has no peer-credential check: IRIX has no
  `SO_PEERCRED` or `getpeereid`. The socket file's permissions are the only guard.
- Some jtreg tests fail for known reasons: `ProcessBuilder/DestroyTest` doesn't know IRIX
  ("Unrecognised OS"), and tests that ask for 2 GB or larger heaps can't reserve them.

Tested on an SGI Octane (2 × 300 MHz R12000, 1 GB) and on an emulated Octane
([iris](https://github.com/techomancer/iris)), both running IRIX 6.5.30. N64 programs need the
64-bit kernel (`uname` says `IRIX64`). Other machines and IRIX releases are untested.

## Building

The JDK is cross-compiled from x86_64 Linux.

### What you need

- **A boot JDK 25 for the build host**, e.g. Debian's `openjdk-25-jdk`.
- **A build JDK from this same tree, for the build host.** jlink and the other build-time
  tools must know the `irix` OS and the `mips64` CPU, which a stock JDK's don't. Build it first
  (it takes the usual time of an x86_64 build):

  ```
  bash configure --with-boot-jdk=/usr/lib/jvm/java-25-openjdk-amd64 \
    --with-jvm-variants=server --with-debug-level=release --enable-headless-only \
    --disable-warnings-as-errors --with-conf-name=linux-x86_64-server-release
  make CONF=linux-x86_64-server-release images
  ```

  Without `--with-build-jdk`, configure would build one itself, with the IRIX defines.
- **An IRIX cross GCC with C++**: [pdaxrom/irix-gcc](https://github.com/pdaxrom/irix-gcc)
  (GCC 15.2.0 and binutils 2.20.1, target `mips-sgi-irix6n32`, with its IRIX 6.5 development
  sysroot). Its default ABI is N32; the JDK needs N64, so put wrapper scripts named
  `mips64-sgi-irix6.5-gcc`, `-g++` and `-cpp` in a directory, each running the real driver with
  `-mabi=64 -march=mips4`:

  ```
  #!/bin/sh
  exec /path/to/irix65-cross/bin/mips-sgi-irix6n32-gcc -mabi=64 -march=mips4 "$@"
  ```

  and symlinks `mips64-sgi-irix6.5-{ar,as,ld,nm,objcopy,objdump,ranlib,readelf,strip}` to the
  binutils.
- **libffi** for N64 (Zero and the fallback linker need it), built with the wrappers and linked
  statically: IRIX's rld has no `$ORIGIN`, so a `libffi.so` next to `libjvm.so` would not be
  found. libffi 3.4.8 accepts the `mips64-sgi-irix6.5` triple after widening one pattern in
  `configure.host` (`mips-sgi-irix6.*` to `mips*-sgi-irix6.*`); configure it with
  `--host=mips64-sgi-irix6.5 CFLAGS="-O2 -std=gnu17 -D_SGI_SOURCE -D_SGI_MP_SOURCE -D_REENTRANT"`
  and keep `libffi.a` alone in a directory of its own.
- **fontconfig headers**: IRIX has no fontconfig, but `libawt_headless` needs its headers to
  compile. A copy of the build host's (`libfontconfig-dev`) in a directory of its own does.

### Configure

```
SYSROOT=/path/to/irix65-cross/sysroot
XTOOLS=/path/to/n64-wrappers/bin          # contains mips64-sgi-irix6.5-gcc etc.
FFI=/path/to/libffi-n64                   # include/, and lib-static/ with libffi.a only

bash configure \
  --build=x86_64-pc-linux-gnu \
  --openjdk-target=mips64-sgi-irix6.5 \
  --with-boot-jdk=/usr/lib/jvm/java-25-openjdk-amd64 \
  --with-build-jdk=$PWD/build/linux-x86_64-server-release/images/jdk \
  --with-sysroot=$SYSROOT \
  --with-toolchain-path=$XTOOLS \
  --with-extra-path=$XTOOLS \
  --with-jvm-variants=server \
  --disable-jvm-feature-g1gc \
  --disable-jvm-feature-zgc \
  --disable-jvm-feature-shenandoahgc \
  --disable-jvm-feature-jfr \
  --disable-jvm-feature-dtrace \
  --enable-headless-only \
  --with-debug-level=release \
  --disable-warnings-as-errors \
  --with-zlib=bundled \
  --with-freetype=bundled \
  --with-fontconfig-include=/path/to/fontconfig-headers \
  --with-libffi-include=$FFI/include \
  --with-libffi-lib=$FFI/lib-static \
  --x-includes=$SYSROOT/usr/include \
  --x-libraries=$SYSROOT/usr/lib64 \
  --with-native-debug-symbols=none \
  --disable-precompiled-headers \
  --with-extra-cflags=-mno-branch-likely \
  --with-extra-cxxflags=-mno-branch-likely \
  --with-conf-name=irix-mips64-server-release
```

What the less obvious options are for:

- **`-mno-branch-likely`: strongly recommended.** GCC fills delay slots with branch-likely
  instructions (`beql`, `bnel`, ...) by default for MIPS IV, and the R10000 family mispredicts
  them far more often than ordinary branches: zlib's deflate is 27% slower with them on an
  R12000. The JIT emits none. If you pass your own `--with-extra-cflags`, keep this flag in it.
- **`--disable-precompiled-headers`: required.** Every native file force-includes the IRIX
  compatibility header first, and a GCC precompiled header has to be the first include.
- **The three `--disable-jvm-feature-*gc`:** required for `server`, `client` and `core` (see
  Limitations). Leave them out for `--with-jvm-variants=zero`; add
  `--disable-jvm-feature-cds` there (CDS is untested with Zero).
- **`--with-zlib=bundled`:** the sysroot has no N64 `libz.so`.
- **`--x-includes`, `--x-libraries`:** libawt needs the X11 headers even with
  `--enable-headless-only`.
- **`--with-native-debug-symbols=none`:** binutils 2.20 can't read GCC 15's DWARF 5.
- **`--disable-warnings-as-errors`:** GCC 15 is newer than the compilers OpenJDK 25 is tested
  with, and its new diagnostics would otherwise stop the build.
- **`--with-debug-level=fastdebug`:** worth using during development: assertions turn many
  backend errors into clean aborts.

### Build

```
make CONF=irix-mips64-server-release images JOBS=8
```

The image is in `build/irix-mips64-server-release/images/jdk/`; copy it to the IRIX machine (it
also runs from an NFS mount, no slower than from a local disk on an Octane).
`make CONF=... hotspot` rebuilds only `libjvm.so`.

## Running

Use the image as any JDK. Things that differ from other platforms:

- **CDS:** a cross build can't run the target JVM, so the image has a class list
  (`lib/classlist`, made with the build JDK) but no CDS archive, and starts without one. Make
  the archive once on the IRIX machine with `bin/java -Xshare:dump` (about 30 s on an Octane;
  warnings about Linux classes such as `sun.nio.fs.LinuxFileSystemProvider` are expected, the
  list comes from an x86_64 Linux JDK). It cuts startup by about a third (`java -version`:
  1.6 s to 1.1 s on a 300 MHz R12000).
- **OpenGL and page 0:** IRIX's rld maps a page at address 0 when it loads the OpenGL libraries,
  which keep per-thread data there. Loads and stores through null then don't fault, so the JVM
  stops relying on faults for null checks once it sees the page (it logs this with
  `-Xlog:os=info`), and recompiles the code compiled so far. Nothing needs setting.
- **`-XX:+IrixBoundThreads`** runs Java threads as bound pthreads. OpenGL programs that also
  start processes need it: libpthread is M:N, and after a fork an unbound thread can lose
  OpenGL's page 0 and crash in libGL. Off by default.
- **`-XX:IrixPageSize=64k`** asks IRIX for larger pages for the heap and stacks (fewer TLB misses).
  Only the sizes the system is set up for work (16k and 64k on the Octane tested). Off by
  default.
- **Floating point:** IRIX starts processes with flush-to-zero on; the JVM turns it off in every
  thread, as Java needs gradual underflow.

For more on OpenJDK itself, see the upstream README below.

---

# Welcome to the JDK!

For build instructions please see the
[online documentation](https://openjdk.org/groups/build/doc/building.html),
or either of these files:

- [doc/building.html](doc/building.html) (html version)
- [doc/building.md](doc/building.md) (markdown version)

See <https://openjdk.org/> for more information about the OpenJDK
Community and the JDK and see <https://bugs.openjdk.org> for JDK issue
tracking.
