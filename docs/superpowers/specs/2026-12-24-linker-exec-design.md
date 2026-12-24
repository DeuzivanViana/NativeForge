# Running installed and compiled programs at a high target SDK

Asked for by the owner on 2026-12-24, after confirming on a phone that the Play Store build of
Termux (target SDK 37) installs and runs packages.

## Problem

An app that targets API 29 or newer may not `execve()` a file in its own data directory on
Android 10 and newer (SELinux denies `execute_no_trans` on `app_data_file`). NativeForge runs clang,
CMake, clangd, bash and the user's console programs from there, which is why it targets API 28.
Mapping code from those files (`dlopen`) is still allowed.

## Solution

Run the system's own dynamic linker, which is allowed, and let it map the program:
`/system/bin/linker64 /data/.../usr/bin/clang args...`. This is what Termux does.

Two halves, because a program is started either by the IDE or by another program:

* **`ExecPolicy`** (`core/common/process`): turns a command into the one to start. `Direct` changes
  nothing; `LinkerExec` rewrites programs and scripts under `/data`. Every place where the IDE starts
  a tool or a program goes through it: builds, clangd, clang-format, terminals, console programs, tests,
  and the remote IDE.
* **`libnativeforge_exec.so`** (`feature/exec`, our own C code): preloaded into those processes. It wraps
  the `exec*` and `posix_spawn*` functions, so make, ninja, CMake, the shell and clang's own children
  follow the same rule. It answers `/proc/self/exe`, which would name the linker, with the program's
  path: clang finds its headers and `ld.lld` that way.

`feature/exec` picks the policy at run time: `LinkerExec` only when the device runs API 29+ **and** the
app targets API 29+. The published build targets 28, so nothing changes for it.

## Rollout

* `release` keeps target 28 and its behavior.
* New build type **`preview`**: target 36, application id suffix `.preview`, so it installs beside the
  normal app with its own data. CI uploads it. The normal build moves only after the owner confirms the
  preview on a phone.
* An instrumentation test on an emulator runs inside the app's own process and SELinux domain
  (`adb shell` and `run-as` are other domains and prove nothing): it checks that direct execution is
  refused, installs the toolchain, and builds and runs programs.

## Security

* Nothing new can run: only the way a program starts changes. Downloads keep needing HTTPS and a
  SHA-256, untrusted projects keep needing the user's confirmation, and consent for the toolchain stays.
* The library adds no download, no permission and no writable code path. It ships in the APK
  (`nativeLibraryDir` is read-only for the app).
* It is preloaded only into processes the IDE starts, never into the IDE itself, exported apps, or
  the `:runner` process.
* A file without execute permission is still refused.

## Limits

* Static executables, and programs that make the `execve` system call without libc, do not start.
* `ps` shows such programs as `linker64`.
* A process started with an empty environment through a system tool (`env -i sh -c clang`) loses the library.
* This makes a high target SDK *possible*. It does not make the IDE acceptable to Google Play, whose policy
  on downloading executable code is a separate matter.

## Other changes a high target brings (preview only)

"All files access" instead of the storage permission for projects in shared storage, a type for the
remote access service, notification and Bluetooth permissions asked at run time, and the Back key
and orientation opt-outs that exported apps already use.
