# Library conflicts between Termux's prefix and Android

## Why

The toolchain's environment puts the prefix's `lib/` on `LD_LIBRARY_PATH`, because Termux
libraries find each other there. Bionic searches `LD_LIBRARY_PATH` before the system folders even
for the dependencies of system libraries. Termux's xz package installs `liblzma.so` (the xz API),
and Android has its own `/system/lib64/liblzma.so` (the LZMA SDK, other functions). A program that
loads Android's graphics libraries (libEGL, libandroid) pulls in `libunwindstack.so`, which then
gets Termux's copy and stops with `cannot locate symbol "CrcGenerateTable"`.

Meson builds and runs a test program with the project's link flags before anything else. For a
full-screen (NativeActivity) project such as Voxel Sandbox those flags link libEGL and libandroid,
so `meson setup` failed with "Executables created by c compiler ... are not runnable". Console runs
already preloaded the system liblzma (`ProgramEnvironment`, a fixed list of one name); build steps
and test runs did not.

The user asked for this to be modular, so that programs can use libraries from both Termux and
NativeForge's own packages.

## Goals

- Every process that runs programs built in the IDE (build steps of every build system, test
  runs, console runs) gets the same environment, from one place.
- The libraries that clash are found on the device, not listed by hand.
- A program that links Termux's copy of a clashing library keeps it.
- Termux's own tools (cmake, python, meson, curl) keep working unchanged.

## Non-goals

- Changing `LD_LIBRARY_PATH` or the prefix layout.
- Graphical runs: their runner host loads libraries itself.

## Approaches

1. **Library conflicts module (chosen by the user).** A class in `core/toolchain` lists the prefix's
   `lib*.so` names that also exist in the system folder and decides, from the two ELF files, which
   system copies to preload. `Toolchain.programEnvironment(needed)` returns it, and every caller
   that runs built programs uses it.
2. Keep the fixed list and apply it to build steps and tests too. Smallest change, but a new
   clashing package needs a code change.
3. Remove `LD_LIBRARY_PATH` and rely on rpath only. Termux binaries without rpath would break.

## Rule

A name is loaded from the system first when all of these hold:

- both `prefix/lib/<name>` and `<system folder>/<name>` exist and are ELF shared libraries;
- Termux's copy has another soname than its file name (`liblzma.so` is `liblzma.so.5`), so no
  Termux program loads that file by the bare name;
- the two copies export no symbol in common, so preloading the system copy cannot replace a
  function that a Termux program calls (this keeps OpenSSL, zlib and the like out: their system
  copies export the same names);
- the program being run does not list the name in its `DT_NEEDED` entries.

On the CI emulator this should select `liblzma.so` and none of libcrypto, libcurl, libexpat,
libjsoncpp, libssl, libxml2 and libz; the emulator smoke test checks it.

## Left to the builder

Reading exported symbols uses the ELF section headers (`.dynsym`); a file without them counts as
unknown and is not preloaded.
