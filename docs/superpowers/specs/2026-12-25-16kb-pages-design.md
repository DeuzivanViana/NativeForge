# 16 KB memory pages

Asked for and approved by the owner on 2026-12-25.

## Why

From 2027-02-01 Google Play refuses updates of apps that target API 35 or newer when a 64-bit library is
not ready for [16 KB pages](https://developer.android.com/guide/practices/page-sizes). `libtermux.so` (the
terminal's native half, from the Termux v0.118.1 AAR) is linked for 4 KB pages, and the runtime template puts it
in every exported app, graphical ones too. Every other library that reaches an app is ready already.

## Approaches

* **Build `libtermux.so` here from Termux's own C file (chosen).** One small file, same behavior.
* Upgrade the Termux libraries: v0.118.3 and v0.119.0-beta.3 are linked for 4 KB as well.
* Write our own terminal: a lot of work for the same result.

## Design

* `feature/terminal` compiles `termux.c`, unchanged from tag v0.118.1, with `max-page-size=16384`. The AAR carries a
  library with the same name; the application convention plugin keeps ours (`pickFirsts`: the project's modules
  come before external libraries), and CI fails if the other one ever wins.
* `ElfPageAlignment` (`core/toolchain`) tells whether a 64-bit ELF file is ready: every `PT_LOAD` segment aligned to at
  least 16 KB, and no writable data after `GNU_RELRO` inside the same 16 KB page and segment.
* After an export, the program and the libraries it loads are checked, and the screen names those that are not
  ready. It is a warning: the app still works on the phones with 4 KB pages.
* CI: `check-page-size.py` checks each IDE APK, the runtime template in it and the bundled packages, and the
  "Run programs" job also runs on an emulator with 16 KB pages.

### Building on a phone with 16 KB pages

Of the 496 programs and libraries in the toolchain's Termux packages, one is linked for 4 KB (checked on 2026-12-25, arm64
and x86_64 alike): `libandroid-spawn.so`, without which CMake and ccache do not start. `feature/exec` builds the same
source for 16 KB, and `SpawnLibrary` puts it in place of the installed one before builds, when a terminal opens and
after `pkg` commands. A library that is ready, such as a future Termux update, is kept. A package that the user adds
from Termux can still have a library that is not ready.

## Limits

* Code that assumes 4096-byte pages (`mmap` offsets, `mprotect`) is not detected.
* 32-bit libraries are not checked: only 64-bit devices have 16 KB pages.
* The NDK's `libvulkan.so` stub is for linking only and never packaged, so it is exempt.
