# NativeForge architecture

## Goals

1. Compile and run C/C++ entirely on an Android device, with no server.
2. Run both console programs (in a real terminal) and graphical programs
   (OpenGL ES, raylib, SFML, SDL3).
3. Download libraries only when a project needs them.
4. Export a program as a standalone APK (name, package id, version, orientation).
5. Keep every subsystem behind a small interface so features can be added
   without touching unrelated code.

## Module graph

```
app ──► every feature/* and core/* module; embeds runtime-template's APK
runtime-template ──► feature/runner, feature/terminal

feature/editor   ──► core/ui, core/lsp
feature/terminal ──► core/ui, feature/metrics
feature/runner   ──► core/project, feature/metrics (+ NDK shim in src/main/cpp)
feature/metrics  ──► core/common          (performance overlay, plain Views)
feature/assets   ──► core/ui, core/assets

core/usecases  ──► core/build, core/packages, core/export (and what they use)
core/codeintel ──► core/lsp, core/build
core/build     ──► core/toolchain, core/project, core/common
core/export    ──► core/toolchain, core/project, core/common
core/packages  ──► core/toolchain, core/common
core/toolchain ──► core/project ──► core/common
core/vcs (JGit) ──► core/common
core/remote    ──► core/codeintel, core/build, core/project (+ Bouncy Castle for its TLS key)
core/lsp, core/assets: no project dependencies
```

* `core/*` modules except `core/ui` are **pure Kotlin/JVM**. They have no Android
  dependency and are covered by JUnit tests that run on any machine.
* `feature/*` modules are Android libraries with UI or platform code.
* `app` is the only place that chooses implementations (`di/AppContainer.kt`).
* `core/usecases` holds the operations that combine modules which stay independent of each
  other: `BuildProjectUseCase` (update bundled libraries, install the project's missing
  packages, build), `ExportAppUseCase`, `ExportWebUseCase` and `ExportStudioUseCase`. The Build button, clangd, the
  remote IDE and the Export screen all go through them, so they cannot drift apart. Each takes
  its collaborators as small interfaces or functions (`ProjectPackages`, `runBuild`,
  `packageApp`) and is tested with fakes; the screens only turn their events into text.

## Key decisions

### Executing a toolchain on Android

On Android 10 and newer, apps that target API 29 or newer cannot `execve()` files from their
writable data directory. The IDE targets API 36 and starts those programs through the system's
dynamic linker, `/system/bin/linker64 <program>`, which only maps their code. Nothing starts a tool or a
built program directly: `Toolchain.execPolicy` (`ExecPolicy` in `core/common`) prepares every
command, and `feature/exec` chooses `Direct` (Android 8 and 9) or `LinkerExec`.
With `LinkerExec`, `libnativeforge_exec.so` (`nf_exec.c`) is preloaded into those processes: it wraps
`exec*` and `posix_spawn*`, so what make, ninja, CMake, the shell or clang start works the same
way, and answers `/proc/self/exe` with the program instead of the linker. Static programs and raw
`execve` system calls are not covered. Tests: `test_nf_exec.py` with glibc's loader, and
`ProgramExecutionTest` on an emulator inside the app's own process (`adb shell` and `run-as` are exempt
from the rule, so they prove nothing). Design:
[2026-12-24-linker-exec-design.md](superpowers/specs/2026-12-24-linker-exec-design.md).

Exported apps are not affected, because they only load libraries bundled in
their own APK. Each project chooses the API level they target
(`ExportSettings.targetSdk`, 28 to 36, 36 by default as Google Play asks): the
manifest patchers write it over the runtime template's, and `TargetSdkAdvice`
lists what the choice means for that app, which the Export screen shows. Raising
`TargetSdk.MAX` means checking the runtime template against that version's
behavior changes first (Back key, orientation on tablets, system bars, permissions).

### One IDE APK per architecture

Most of the APK is bundled libraries (`app/bundled-packages/`, one archive per
library and architecture), so `app` has a product flavor per ABI (`IdeAbi` in
build-logic: `arm64`, `arm`, `x86_64`). Each flavor packages only its native
libraries (`ndk.abiFilters`) and, through `BundledPackagesTask`, only its
architecture's archives plus an index filtered to them. The app takes its ABI
from `BuildConfig.ABI` (`di/BundledAbi.kt`): an armeabi-v7a APK on a 64-bit
phone runs as a 32-bit process, which `Build.SUPPORTED_ABIS` would not show.
Releases publish arm64-v8a and armeabi-v7a; x86_64 is for the emulator.

### Projects outside the workspace

Workspace projects are folders of `files/workspace/` and are named by their
folder. A project can also live in any folder of shared storage or an SD card:
the same target SDK gives the classic storage model, so with
`READ/WRITE_EXTERNAL_STORAGE` the toolchain, clangd and JGit use ordinary
paths. The folder is chosen with `ACTION_OPEN_DOCUMENT_TREE`;
`DeviceFolders.pathOf` maps an `externalstorage` tree URI to its path, and
other providers (cloud drives) are copied into the workspace instead.
`FileSystemProjectRepository` keeps the linked paths in
`files/linked-projects.json`, and such projects are keyed by their canonical
path (`Project.key`), which the navigation routes carry. Shared storage is
mounted noexec, so `Project.buildDirectory` points to
`files/external-builds/<name>-<hash>/`, and `ProgramRunner` copies programs
that Make or Ninja wrote into the project folder to `files/run/staged/`
before running them. Removing such a project from the list deletes only its
build folder.

### Toolchain from Termux packages

clang, lld, cmake, ninja, make and pkgconf are installed from the Termux APT
repository into `files/usr`, mirroring Termux's own layout (`files/usr` is the
prefix, `files` is the sysroot). Termux binaries hard-code
`/data/data/com.termux/files/usr`, which we handle without patching ELF files:

* clang receives `--sysroot=<files>` and `--target=<triple>24` explicitly;
* `LD_LIBRARY_PATH` and `PATH` point at our prefix (`ClangToolchain.environment()`);
* text files (scripts, `.pc`, CMake configs) are rewritten by `PrefixRelocator`;
* the one path binaries must not keep, Termux's `bin/sh` (ninja, make and cmake
  run commands through it), is rewritten in place by `TermuxShellPatch` to a
  same-length spelling of `/system/bin/sh` (`ClangToolchain.prepare()`).

### Android-targeted libraries from a separate index

Termux builds SDL, SFML and friends for X11, which cannot draw on an Android
Surface. Graphical libraries are therefore built with the NDK and described by a
JSON index (`JsonIndexSource`, format in `packages/README.md`). They install into
`files/android-libs/<name>` and contribute include/lib flags and CMake prefixes
through `NativeDependency`.

### Terminal

`ProgramRunner.openShell` asks `core/toolchain`'s `ShellSetup` what to start:
Termux's bash with a generated `--rcfile` (sourcing the relocated
`$PREFIX/etc/profile` and `~/.bashrc`), or `/system/bin/sh` until bash is
installed. `ShellSetup.prepare()` also writes `$PREFIX/bin/pkg` (and `apt`), a
script that runs `app_process` with the app's APK (`$NATIVEFORGE_APK`) and
`io.nativeforge.app.cli.PkgMain`: the app's package manager without a Context,
with the command logic in `core/packages`' `PackageCli`. Termux's compiled-in
paths are redirected through the environment (`TERMINFO`, `INPUTRC`,
`SSL_CERT_FILE`, `GIT_EXEC_PATH`, in `ClangToolchain.environment()`).

The shell opens in `TerminalSessionsActivity`: several sessions as tabs (new,
switch, rename, close, a list with each session's state and folder). Sessions
live in the process-wide `ShellSessions` (ordering, selection and names in the
unit-tested `TerminalSessionList`), so leaving the screen keeps them running.
Programs run from the IDE or an exported app use `ConsoleActivity`, one session
that ends with the screen; both share `TerminalPane` (view, extra keys, pinch
zoom). Exported apps drop `TerminalSessionsActivity` from their manifest.

### Runtime hosts

| Runtime | Program artifact | Host |
| --- | --- | --- |
| `CONSOLE` | executable | `ConsoleActivity` (Termux terminal emulator, PTY) |
| `NATIVE_ACTIVITY` | `libmain.so` exporting `ANativeActivity_onCreate` | `NativeProgramActivity` + `libnativeforge_shim.so` |
| `SDL3` | shared object exporting `SDL_main` | `SdlProgramActivity` (SDLActivity with the SDL 3.4.22 Java glue) |
| `SDL2` | shared object exporting `SDL_main` | `Sdl2ProgramActivity` (SDL2's glue, moved to `org.libsdl.sdl2`) |

`NativeActivity` can only load libraries packaged in the APK, so it loads a tiny
shim that `dlopen()`s the user's program (path passed through an environment
variable) and forwards `ANativeActivity_onCreate`. Programs run in the `:runner`
process, which is killed between runs so native globals start fresh and a crash
never takes the IDE down.

Programs reach Android's Java-only APIs (dialogs, file picker, speech, notifications,
location, fingerprint, storage, APK files...) through the bundled `android-bridge` library
(`packages/android-bridge`): `libnfandroid.so` finds the Kotlin objects of
`feature/runner/.../bridge/` in `JNI_OnLoad`, which runs because hosts load it with
`System.load`, and answers come back in one event queue (`nf_poll_event`). The same
classes are in `runtime-template`, so exported apps have them too.

Some Android APIs deliver results only to a Java callback, which native code
cannot implement. The hosts' module provides small static helpers for those,
found by name through the activity's class loader (`FindClass` on a native
thread only sees system classes) and kept whole by R8:
`io.nativeforge.feature.runner.NfcReader` turns on NFC reader mode and queues
each `android.nfc.Tag` for the program to `poll()` (see the "NFC tag reader"
and "NFC toolkit" examples; the toolkit also writes, locks and sets passwords
with the regular `android.nfc.tech` classes), and `io.nativeforge.feature.runner.FileOpener`
hands a file to other apps with Open with (`open`) or Share (`share`) through the
module's `ProgramFileProvider` (authority `<applicationId>.programfiles`, so the exporter's
manifest patcher renames it per app; see the "Expert file manager (Inode)" example).
Their names and JNI signatures are an API that user programs and
exported apps rely on, so change them only compatibly.

Shared storage (Documents, Download...) is reached with ordinary paths in both
places: programs run from the IDE have the access the IDE holds, READ/WRITE_EXTERNAL_STORAGE
up to Android 10 (SDL programs can ask with `SDL_RequestAndroidPermission`) and
"All files access" (MANAGE_EXTERNAL_STORAGE) from Android 11 on; exported apps target
API 30 or newer unless the user chose less, so on Android 11+ they may create
files in Documents and Download without a permission and need
MANAGE_EXTERNAL_STORAGE ("All files access") to see other apps' files. `runtime-template` sets `requestLegacyExternalStorage` for Android 10,
and its `LauncherActivity` skips the legacy permissions where Android ignores
them (`AppPermission.isObsoleteOn`). The "Save text to Documents" and "Mini file
explorer" examples show both paths.

### Exporting APKs on the device

There is no aapt2 or Gradle on the phone, so export works on binary files:

1. `runtime-template` is built once, at IDE build time, and embedded in the IDE
   as `assets/runtime/template.apk`. It is shrunk with R8 and carries no Compose
   (the console is plain views) and no IDE resources (project templates are
   excluded in its `packaging` block); CI fails if its dex grows past 4 MB.
2. `ManifestPatcher` edits the template's compiled `AndroidManifest.xml` (AXML):
   package id, label, version, orientation, and every string prefixed with the
   template package (permissions, provider authorities). It also inserts the
   `<uses-permission>` elements picked on the export screen
   (`ExportSettings.permissions`); the template declares none, and its
   `LauncherActivity` asks for the dangerous ones before starting the program.
3. `ApkExporter` drops the template's signature and other ABIs, adds the
   program as `lib/<abi>/libnf_program.so` with the runtime libraries it loads
   (`RuntimeLibraries`: a library is kept when its file name or soname appears in
   the program or in a kept library, which covers DT_NEEDED and `dlopen("libx.so")`),
   the project's `assets/` folder under `assets/assets/`, and writes
   `assets/nativeforge/launch.json` (a `LaunchSpec`). On start, the exported
   app's `LauncherActivity` copies `assets/assets/` to `<files dir>/assets`
   (`BundledAssets`, once per install or update) and starts the program in the
   files dir, so `fopen("assets/x")` works as in the IDE.
4. `ApksigSigningEngine` signs with v1+v2+v3 using a per-install key from
   `SigningKeyStore`, or a keystore the user created or imported
   (`app/.../signing/SigningKeyRepository`, files read by `Keystores`, JKS by
   `JksKeystore`), so exported apps can be updated in place.

App bundles (AAB) follow the same steps on the bundle layout. At IDE build time
`copyRuntimeTemplate` stores the template's bundle without `base/dex/` and
`base/lib/` as `assets/runtime/bundle-skeleton.zip` (those files are identical
in the APK, so they are taken from there). `ProtoManifestPatcher` edits the
protocol buffer manifest through the small wire-format codec in
`bundle/Protobuf.kt`, `base/native.pb` is trimmed to the included ABIs, and the
bundle gets a JAR signature only, with `META-INF/MANIFEST.MF` first.

### Exporting an Android Studio project

`StudioProjectExporter` writes a zip and builds nothing: it fills in `studio-template.zip`, made with the IDE from
`studio-template/`, the sources of the program hosts and the index of the bundled libraries of all architectures.

* The user's project goes unchanged into `app/src/main/cpp/`. `:app` is the runtime template, and `:runtime:*` are the hosts as source.
* `nativeforge/project.cmake` holds the project's settings. `nativeforge.cmake`, given to CMake with `-C`, downloads the
  libraries (SHA-256 checked) and sets the flags and variables that `core/build` sets on the phone. `program.cmake` puts
  the program into the app as `libnf_program.so`, with the shared libraries it needs.
* The built-in build has a CMake file of its own (`builtin/`); Make, Ninja and Meson run from `external/` with the NDK's clang.
* Manifest, launch specification, assets and libraries equal those of NativeForge's own APK, which CI checks. The program
  itself is compiled by the NDK's clang, so its machine code differs.

### Exporting to the web (WebAssembly)

Console programs can also be exported as a web page. Emscripten does not fit on
a phone (its own LLVM, Node.js and Python), so the export uses the clang and
wasm-ld that the toolchain already has, with the `wasm32-wasip1` target and the
WASI sysroot of Termux's `wasi-libc` package (C, C++ and compiler-rt builtins,
downloaded once after a consent dialog):

1. `WasiToolchain` (`core/toolchain`) wraps the device toolchain. Its flags start
   with `--no-default-config`, so clang ignores the `clang.cfg` written for
   Android (target, `-L<prefix>/lib`, which holds Android's `libc.a`, and
   `-rpath`). It links wasi-libc's signal, clock, mmap and getpid emulations and
   a 1 MiB stack, and links the wasm builtins into the resource directory of the
   installed clang when `wasi-libc` was built for another clang version.
   Packages contribute only header folders outside the Termux prefix
   (`webDependencies`), so header-only libraries work. ncurses is replaced by
   NativeForge's web curses (`resources/.../toolchain/wasm/curses/`: `curses.h`,
   `ncurses.h`, `ncursesw/*`, `panel.h`, `nfcurses.c`, `nfpanel.c`), unpacked to
   `files/wasm-libs/curses/` and compiled with the program through
   `NativeDependency.sources`, when the project lists an ncurses package or a
   source includes a curses header; `-lncursesw`-style linker flags are dropped.
   It keeps windows in memory and draws the changes with ANSI sequences on the
   alternate screen; `getch()` polls stdin with its timeout and decodes xterm
   keys, SGR mouse reports and `CSI 8;rows;cols t` size reports.
   Programs that include `<termios.h>`, `<sys/ioctl.h>` or `<signal.h>` get headers for what
   wasi-libc leaves out (`resources/.../toolchain/wasm/terminal/`): the terminal size,
   `sigaction()` and termios settings, of which only ECHO has an effect: a private mode
   (`CSI ? 7012 l`) tells the page not to show typed lines that the program draws itself.
   Projects with `.pyx` files or `#include <Python.h>` get Python (`webPython`): the bundled
   `python-wasi` package (CPython and its standard library as one static library, see
   `packages/README.md`), plus a `CodeGenerator` that runs Cython on the device to turn each
   `.pyx` into C. The project's CMake or Meson files are not read: a `.pyx` gets Cython's
   `--embed` (its own `main()`) when no C file has a `main()` and it is the only one or is
   called `main.pyx`.
2. The export screen builds with the built-in build system into
   `build/web/<type>/`, so web objects never replace Android ones. A failed
   build shows every error (`BuildFailureLog`, undefined symbols summed up) instead
   of clang's last line.
3. `WebExporter` (`core/export`) writes `exports/web/<name>/` and
   `exports/<name>-web.zip` with a self-contained `index.html`, the `.wasm` and
   a README. The page inlines the module and the project's `assets/` (base64),
   the WASI preview 1 host (`resources/.../web/wasi.js`: args, environment,
   clocks, random, an in-memory file system with the assets preopened at `/`,
   stdin) and a terminal (`page.js`: ANSI colours, `\r`, clear screen; on the
   alternate screen, `?1049h`, a grid of cells with cursor addressing, raw keys,
   a key bar for phones, taps as mouse reports and size reports on resize; the
   size at start goes in `LINES`/`COLUMNS`). Its
   Content-Security-Policy allows only that script and style by SHA-256 plus
   `'wasm-unsafe-eval'`, with no network access. Modules over 4 MB (Python) are embedded
   gzip-compressed.
4. Programs run on the page's thread. With JavaScript Promise Integration
   (Chromium 137+, Android WebView) `fd_read`, `fd_write` and `poll_oneoff` are
   `WebAssembly.Suspending` imports: input is typed in the terminal, output
   appears while the program runs, `sleep()` does not spin and Stop works. A
   `poll_oneoff` read subscription on stdin waits for input or its timeout.
   Other browsers ask for input with `prompt()`. The export screen previews the
   page in a WebView loaded as data, without file, content or network access.

Graphical runtimes (SDL, raylib, OpenGL ES) are not exported to the web.

### Independent build systems

`BuildSystemRegistry` holds four `BuildSystem`s, chosen per project by
`ProjectConfig.buildSystem`. None depends on another:

| Kind | Command | Notes |
| --- | --- | --- |
| `SINGLE` | packages' code generators, then clang per file, then link | incremental, sources from `sourceDir`; generated headers in `build/<type>/generated` |
| `CMAKE` | `cmake -G Ninja` or `-G "Unix Makefiles"`, then `cmake --build` | packages are added through `CMAKE_<LANG>_STANDARD_LIBRARIES`, so any CMakeLists links them; the program comes from the File API reply (`CMakeFileApi`): `runTarget`, else `cmakeTarget`, else the only program or the one that is not a test (`CMakeRunTarget`); CTest runs through `CMakeBuildSystem.testCommand`; with `cmakePreset`, `cmake --preset` applies first (see below) |
| `MESON` | `meson setup` (only when the folder is new or its options changed; a stamp records them) with a generated native file, then `ninja` | Meson and Cython are bundled pure-Python packages run by Termux's `python` (`build.tools` in `index.json`); compilers, flags and packages come from `nativeforge-native.ini`; the program comes from `meson-info` introspection (`MesonIntrospection`), chosen like CMake's; `meson test` runs through `MesonBuildSystem.testCommand` |
| `MAKE` | `make -C <root> -jN SHELL=/system/bin/sh` | `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS`, `LDLIBS` in the environment |
| `NINJA` | `ninja -C <root>` | `clang.cfg`/`clang++.cfg` next to the compilers carry the target and sysroot |

A CMake project with `cmakePreset` set is configured with `cmake --preset=<name>` plus the same
`-C` script as any other. CMake puts the preset's variables in the cache first, then runs the
script, then applies `-D`, on every configure. So the script forces the compilers, appends the
preset's flags, libraries and `CMAKE_PREFIX_PATH` to NativeForge's (`$CACHE{...}`), and leaves
`CMAKE_BUILD_TYPE` to the preset (`CMakeInitialCache`). The folder is always `build/<preset>`,
whatever `binaryDir` says (`CMakePresetChoice`), and the build runs `cmake --build <folder>`: build
and test presets are only read to find which configure preset has the tests. `CMakePresets`
(core/project) lists the presets for the IDE; CMake stays the judge of the file. CMake on the phone
says `${hostSystemName}` is `Android`, so presets limited to `Linux` are disabled there.

The CMakeLists.txt and Makefile that templates generate are portable: NativeForge
sets `NATIVEFORGE` (a CMake cache entry, an environment variable for Make) and
gets its usual shared library and libraries; without it a desktop branch builds an
executable and finds the same packages with `find_package()` or `pkg-config`.
The package → desktop mapping is `DesktopLibraries` (core/project). Templates using
`native-app-glue` are Android only (CMake still builds them with the NDK's
toolchain file); LVGL examples have no desktop build yet.

External builds don't say where the program is, so `ArtifactLocator` picks the
newest ELF of the right kind (read from its header, not its name) written since
the build started, then the last program the compiler shims linked, unless
`artifactPath` is set.

Makefiles written for desktop systems call `gcc`/`g++` by name and overwrite
CFLAGS/LDFLAGS. During Make and Ninja builds, `CompilerShims` puts scripts named
`gcc`, `g++`, `cc`, `c++`, `clang` and `clang++` first on PATH (in
`usr/libexec/nativeforge/bin`). They add the Android target, the project's
packages (as `-I`/`-L` ahead of vendored copies), drop desktop-only libraries,
and link a shared library with the NativeActivity entry point for graphical
runtimes. Commands that already carry NativeForge's flags (`-DNATIVEFORGE=1`,
also present in LDFLAGS) are left alone apart from that clean-up.
`ProjectDetector` fills `nativeforge.json` for cloned or imported folders.

### Editor highlighting

The editor is sora-editor with TextMate grammars (`feature/editor`). Grammars are listed in
`assets/textmate/languages.json` and registered when a file of that language first opens
(`TextMateBootstrap.ensureLanguage`), after the grammars they include or embed
(`GrammarDependencies`, checked against the files by a test). Sora already draws
only the visible lines and lays out long files in the background, but its TextMate
analyzer tokenizes every line before it shows any color, because a TextMate state
depends on all the lines above (the C++ grammar runs at about 1 ms per line on a desktop
JVM). `highlight/ProgressiveTextMateAnalyzer` replaces that analyzer and keeps sora's
tokenizer: `ProgressiveHighlighter` runs the exact pass from the top in small published
steps, colors a screen far ahead of it by starting a few lines above with the initial
state (corrected when the exact pass arrives), and after an edit stops re-tokenizing at
the first line that ends in the same state as before. The controller reports the visible
lines from scroll events. `HighlightMode` picks less work for big files: above 1 MB or
20 000 lines only the lines around the screen are analyzed (no word completion, no block
lines), above 8 MB the text is plain. Lines over 10 000 characters are not tokenized.
The browser IDE uses CodeMirror 6, which already parses incrementally around the viewport.

### Code intelligence (clangd)

`core/lsp` is a small JSON-RPC/LSP client with no Android dependency.
`core/codeintel` starts clangd from the installed toolchain, writes the compile
database from the same `BuildRequest` the build uses (`CompileDatabase`), and
puts the Android target and sysroot in clangd's user config, so the database
stays identical to the real compile. The app's `CodeIntelService` keeps open
documents in sync (debounced full-text changes), exposes diagnostics as a
`StateFlow`, and implements the editor's `EditorIntelligence` interface for
completion. clang-format runs as a separate process with
`--output-replacements-xml`; its byte offsets are converted to UTF-16.

### Crash reports

An exception that escapes any thread ends an Android app, so threads around process
pipes (which throw "Stream closed" or "Broken pipe" when a process is stopped) are
started with `core/common`'s `BackgroundThreads`, never as plain threads. Crashes that
still happen are kept on the device: `CrashReportStore` (`core/common`, plain text files
in `files/crashes/`) is filled by the app's `CrashReporter` from an uncaught exception
handler, from `feature/runner`'s native signal handler (`nf_crash_handler.c`, IDE
process only; it chains to debuggerd so tombstones still happen) and, on Android 11+,
from `ApplicationExitInfo` (tombstones decoded by `TombstoneDecoder`). The next start
shows new reports; Settings lists them. Nothing is uploaded.

### Performance overlay

A project's `performanceOverlay` (Build settings › Run as) shows live numbers while the
program runs from the IDE; exported apps never show it. `core/common`'s `metrics` package
does the work that can be tested on the JVM: `ProcessSampler` reads `/proc/<pid>/stat`,
`status` and `task/*/stat` (CPU %, RSS and peak, threads and the busiest ones, context
switches, major faults) and the cores' `scaling_cur_freq`; `GpuProbe` tries the known GPU
sysfs files once and stops if SELinux blocks them (most recent phones); `FrameTracker`
turns frame counters into FPS, frame times and stutters; `MetricsText` writes the lines.
`feature/metrics` samples on a background thread about once a second, only while the host
is visible (`PerformanceMonitor`), adds what only Android knows (battery, thermal status,
malloc heap, graphics memory from `Debug.MemoryInfo` every few samples) and draws it:
`PerformanceOverlay` is a panel window over the graphical hosts that never takes focus
(a tap on it collapses it to one line, a drag moves it; other touches reach the program); `ConsoleMetricsBar` is a bar above the terminal that samples the program's pid.
FPS comes from the shim's `frame_stats.c`, which PLT-hooks the program's own libraries
(never system ones) for `eglSwapBuffers`, `SDL_GL_SwapWindow`, `SDL_RenderPresent` and
`vkQueuePresentKHR`; nothing is hooked while the overlay is off.

### Read-only projects

`readOnly` in `nativeforge.json` (project card menu › Read-only, or the workspace menu) opens
a project to view, build and run it without changing its sources. The rule is enforced where
the app writes source files, not in the UI alone: `CodeEditorController.readOnly` turns off
Sora's input and every editing command (format, rename, replace, move lines, paste);
`WorkspaceViewModel.save` and auto save refuse to write; the explorer, "Replace in project",
rename symbol and format refuse through `WorkspaceHost.refuseIfReadOnly`; the remote IDE
answers 403 to file writes and opens read-only CodeMirror editors. Builds (`build/`), git,
the terminal and the settings dialogs still work: they are explicit actions, and the settings
write `nativeforge.json`, which is how the mode is turned off. Turning it on saves pending
edits first.

### Asset viewer

`core/assets` holds pure-JVM parsers (OBJ, STL, PLY, glTF/GLB, TGA) so they can
be unit tested; `feature/assets` renders them (Compose for images, audio and
fonts, a GLES 3 `GLSurfaceView` for models). Opening a file whose extension maps
to an `AssetKind` shows the viewer instead of the editor.

A model becomes one `Mesh`: vertex arrays, `MeshPart`s (runs of triangles with one
material), metallic-roughness `Material`s and `TextureSource`s, which stay encoded until
they are drawn. In `feature/assets/model`:

* `ModelRenderer` draws the parts, solid ones first and translucent ones from back to front,
  with `GpuMesh` (buffers), `GpuTextures` and `ModelShaders`. It only draws when asked.
  The studio light is a formula in the shader, so there is no environment image to load.
* `GpuTextures` decodes one image per frame, so the model appears at once and can be turned
  meanwhile. `TextureBudget` shrinks images to keep all of them within 192 MB.
* `ModelTools` holds the menus. They change an immutable `ModelViewOptions`, which the GL
  thread reads; the camera is an immutable `OrbitCamera` (`core/assets`, tested there).

To add a view of the surface: an entry in `Shading`, its string and a line in the fragment
shader. The renderer calls nothing of Android but `GLES30`, so it can also run on a computer
over a small stand-in for that class.

### Remote access (browser IDE)

The phone can serve the IDE to a browser on a computer (Home › cast icon). All
work still happens on the phone; the browser is the screen and keyboard.

* `core/remote` is pure JVM: a small HTTP/1.1 + WebSocket server on blocking
  sockets (`http/`), pairing and session tokens (`security/AccessControl`), the
  TLS key (`security/TlsIdentity`), peer/host/origin rules
  (`security/NetworkPolicy`), project-confined file access (`ProjectFiles`),
  terminal sessions that survive reconnects (`TerminalHub`), clangd for the
  browser (`CodeIntelHub`), project search (`SearchApi`), source control (`GitApi`)
  and the routes (`RemoteServer`). The app plugs in
  through `RemoteBackend` (`app/.../remote/AndroidRemoteBackend`): the same
  project repository, package manager, build service, settings and theme as
  the screens.
* The web UI lives in `core/remote/src/main/resources/.../web/` as plain ES
  modules with no build step. CodeMirror 6 and xterm.js are copied unchanged
  from npm by `core/remote/web/vendor.sh` (checked against `vendor.sha256`)
  and loaded through an import map. `StaticAssets` serves them gzip'd under a
  content-hash prefix (`/a/<hash>/`, cached for a year); `web/MANIFEST` lists
  the files that make up the hash. `js/app.js` pairs and routes, `home.js` is the
  projects page and `workspace.js` one project, with its side panels (`search.js`,
  `git.js`), command palette, previews and diffs (`views.js`) in their own modules.
* The page applies the app's palette as CSS variables and turns the selected
  editor theme (the same TextMate JSON the app uses) into a CodeMirror theme;
  changing the theme in the app updates open browsers.
* Browser settings (`web/js/settings.js`, gear icon or Ctrl+,): interface size
  (CSS `zoom`), editor font, size, line height, ligatures, tab width, wrap,
  format/auto save and terminal font size. They start from the phone's values
  sent with the theme and only the changes are kept, in the browser's
  `localStorage` (`nf-prefs`); the phone and other browsers are not affected.
* Right-click menus (`menu()` in `web/js/util.js`) in the editor, tabs,
  explorer, terminals, output and problems; Shift+right-click keeps the
  browser's own menu. Duplicating uses the `copy` file operation and "Open in
  terminal" passes `dir` to `/api/terminals`, both confined by `ProjectFiles`.
* `RemoteAccessService` is a foreground service with a partial wake lock and
  a high-performance Wi-Fi lock, so builds and terminals keep running with the
  screen off; it stops after the user's idle time. Terminals use Termux's PTY
  JNI through `com.termux.terminal.PtyBridge` (raw bytes for xterm.js).
* Terminals and the streamed program carry their project's key. Leaving a project in
  the browser sends `project.close`: its console and streamed programs end, and a
  build in progress no longer starts one. Its shells keep running and come back when
  the project is opened again. Reloading the page ends nothing.
* `RemoteScreenActivity` (on by default, "Black screen while on") shows pure
  black full screen while remote access runs: OLED pixels stay off, but the
  screen stays on and unlocked with NativeForge in front, which Android
  requires before the browser may start graphical programs (background
  activity starts are blocked). A tap shows the address and buttons for 10
  seconds. The runner's placeholder on the phone behaves the same way while a
  streamed program runs (`RemoteRun.blackScreen`).
* Graphical programs started from the browser are streamed to it by default
  (the run button's menu can send them to the phone's screen instead):
  * `AndroidProgramStream` (app) creates a private `VirtualDisplay` whose
    surface is the input of the hardware H.264 encoder, and a local socket
    for input. Android only lets an app launch activities on displays it may
    embed into, which its own virtual display is not, so the host activity
    still opens on the phone (showing a note) and the program draws into a
    `Presentation` on the virtual display (`feature/runner/.../RemoteHost`).
    SDL's surface view moves into the presentation; NativeActivity gets the
    presentation window's surface and input queue instead of its own. The
    presentation is made from the application context, so it does not stop
    with the activity, and the hosts keep the program running without focus.
  * `RemoteInputBridge` (in the `:runner` process) reads the browser's keys,
    mouse and touches from that socket (only this app's uid may connect) and
    injects them with `Window.injectInputEvent` into the presentation's
    window, so programs see them like a USB keyboard and mouse.
  * The display follows the size of the browser's panel (`resize` messages;
    `AndroidProgramStream.resize` starts an encoder of the new size and points
    the display at it; the presentation ignores the cancel Android sends when
    its display changes). When the program asks for a window size it keeps
    that size instead and the browser letterboxes it: SDL reports
    SDL_CreateWindow's size and resizable flag through `setOrientationBis`,
    and for raylib, whose InitWindow size Android ignores, the native shim
    redirects the program's PLT slot for `InitWindow` (`plt_hook.c`) and
    waits in `NativeProgramActivity.onProgramWindow` until the surface has
    the new size, before raylib sets up its framebuffer.
  * Mouse hovering is bracketed with HOVER_ENTER/HOVER_EXIT as on a real
    device: raylib treats a pointer that never entered hovering as a finger.
  * `ScreenHub` (`core/remote/screen`) fans the encoded frames out over
    `/ws/screen` with a queue per browser (a slow browser drops back to the
    next key frame instead of stalling the encoder) and turns browser input
    into Android key codes and pixels (`KeyMap`, `StreamSize`). The page
    decodes with WebCodecs (`web/js/screen.js`). Pointer and wheel input come
    as small binary messages (13 and 17 bytes), keys and control as JSON.
  * Quality adapts (`AdaptiveQuality`, `StreamQuality`): a browser whose queue
    overflows or stays long, or whose decoder drops frames (`lag`), steps the
    stream down (less bit rate, then 30, 20 or 15 fps); short queues for 8 s
    step it back up. Bit rate changes on the running encoder; a new frame rate
    cap (`max-fps-to-encoder`) starts a new one. The app's `ThermalMonitor`
    caps it on a hot phone (30 fps from MODERATE, 20 from SEVERE), and with no
    browser watching for 5 s the encoder idles at 10 fps. The stream prefers a
    hardware encoder that takes a surface (`MediaCodecList`) and holds a
    low-latency Wi-Fi lock only while the program runs.
  * The same `ThermalMonitor` lowers the CPU priority builds start at
    (`JvmProcessRunner`'s `priority`: the starting thread's nice value, which
    make, ninja and clang inherit).

See `docs/SECURITY.md` for the security model.

### Git

`core/vcs` wraps JGit 5.13 (Java 8 APIs, which Android supports) behind
`GitClient`. JGit is configured to ignore system/user config, never run hooks
and never create symlinks; clones are HTTPS-only without submodules. See
[SECURITY.md](SECURITY.md).

`GitClient.kt` holds the repository plumbing (`withGit`, status, clone, pull,
push, the shared merge); each topic is a file of extension functions on
`GitClient`: `GitIndex.kt` (stage, commit, amend, .gitignore), `GitBranches.kt`,
`GitHistory.kt` (log, commit details, revert, undo, abort), `GitRemotes.kt`
(remotes, fetch), `GitStash.kt`, `GitTags.kt`. Every operation opens the
repository through `withGit`, which applies the safety settings and the commit
identity in memory only. Tests use the internal constructor that accepts local
remotes (a bare repository in a temporary folder). In the app, `WorkspaceGit`
runs them one at a time for the Changes tab and its dialogs (`GitDialogs.kt`),
and `GitCredentialStore` keeps sign-ins by host.

## Extension points

| To add… | Implement | Register in |
| --- | --- | --- |
| A build system (xmake…) | `BuildSystem` + a `BuildSystemKind` value | `BuildSystemRegistry.default()` |
| A package repository | `PackageSource` | `AppContainer.packageSources` |
| A project template | `ProjectTemplate` (or a `SimpleTemplate`) | `ProjectTemplates.all` |
| A runtime (e.g. GLFW-style host) | host `Activity` + `RuntimeKind` value | `ProgramLauncher.hostFor()` |
| A diagnostic format | `DiagnosticParser` | `BuildExecutor` constructor |
| A code generator (like `slint-compiler`) | `generators` in the package's index entry | nothing: `SingleSourceBuildSystem` runs it for matching files |
| An editor language/theme | TextMate grammar/theme JSON | `assets/textmate/languages.json`, `EditorLanguages` (file names, line comment), `GrammarDependencies` (grammars it includes), `EditorTheme` |
| A screen | Composable + ViewModel | `Routes` / `NativeForgeNavHost` |
| A workspace feature (panel, command) | a `Workspace<Feature>` part taking `WorkspaceHost` | `WorkspaceViewModel` (one delegating function per screen action) |
| A remote (browser) API | route in `RemoteServer.authenticated` + UI in `web/js/` | `RemoteBackend` when it needs the app |
| A step before or around every build | `BuildProjectUseCase` (`core/usecases`) | nothing: every caller builds through it |

### Keeping screens small

A screen with many features keeps one view model as its API but no feature logic in one
file. The workspace is the model: `WorkspaceViewModel` owns the screen state, open documents
and editors and implements `WorkspaceHost`; `WorkspaceFiles`, `WorkspaceGit`, `WorkspaceSearch`, `WorkspaceIndentation`,
`WorkspaceIntel`, `WorkspaceConfig` and `WorkspaceBuild` each take the host plus only the
services they use (never the whole `AppContainer`), and are tested with `FakeWorkspaceHost`.
Other view models get only what they use too, built by the factories in
`di/ViewModelFactories.kt` (`homeViewModel()`, `exportViewModel(name)`...); steps that are
not about showing things (building, exporting) live in a use case in `core/usecases`.
Rules that do not need Android (paths, parsing, file formats) go to a `core/*` module instead,
like `ProjectFiles` in `core/project`. Large template sources are resource files, not Kotlin
strings. When a file passes ~500 lines, split it along features before adding more.

## Conventions

* All code, comments and docs in English.
* User-visible text of the Android modules is in string resources (English only for now).
  The app keeps one file per screen (`res/values/strings_<screen>.xml`) and shared button
  labels and words in `strings.xml`; `core/ui`, `feature/*` have their own `strings.xml`.
  Composables read them with `stringResource`, view models and services through
  `AppContainer.strings` (`AppStrings`). A translation adds `res/values-<language>/` folders
  with the same file names and keys. Messages produced in `core/*` (errors, template names,
  build step descriptions) and output of the compiler, Git and other tools are not resources yet.
* Errors crossing module boundaries use `Outcome<T>` with a typed `NfError`.
* Long-running work exposes cold `Flow`s of events (`BuildEvent`, `InstallEvent`).
* Blocking I/O runs on injected dispatchers (`DispatcherProvider`, `AppContainer.dispatchers`).
  Heavy work nobody waits for (project summaries, git status, starting clangd) goes to
  `background`: in the app a small pool at nice 5 (`AppDispatchers`), below the UI thread but
  still in the foreground CPU group, so it never takes frames; clangd inherits that priority.
  The main thread does no file access: not on a keystroke, not while a screen opens.
* State that changes with every key (the editor's caret, undo) is read only by the small
  composables that show it, never at the top of a screen.
* Gradle configuration lives in `build-logic` convention plugins; module build
  files only declare their namespace and dependencies.
* Every pure module ships unit tests next to its sources.
