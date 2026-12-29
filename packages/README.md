# Android library index

Graphical libraries must be built for the Android platform (SurfaceView/EGL),
not for X11, so they cannot come from the Termux repository. NativeForge reads
them from a JSON index instead.

The IDE ships its own index inside the APK (`app/bundled-packages/`, copied to
`assets/packages/` with only the APK's own architecture and `all`, and
read through the `asset:` URL scheme), so SDL3, raylib, SFML,
native-app-glue and opengles (EGL/GLES headers, which Termux's ndk-sysroot
deletes) show up under "Android graphics" with no network access.
Extra remote indexes can be added at build time with
`-Pnativeforge.packageIndexUrl=<url>`, or by users in Settings › Package
repositories (HTTPS only). Every package is an archive per ABI. Sources are
searched in order: bundled, build-time, user repositories, then Termux.

### Hosting your own repository

Put `index.json` and the archives on any static HTTPS host (GitHub Pages works)
and add the index URL in Settings. A relative `downloadUrl` such as
`aarch64/foo-1.0.tar.xz` is resolved against the index URL, so the folder can be
moved without editing the index. Every entry needs a `sha256`: entries without
one are ignored, and archives are rejected when their SHA-256 does not match.

## Rebuilding the bundled libraries

```bash
export ANDROID_HOME=~/android-sdk          # NDK 27.2.12479018 and CMake 3.31.6 installed
WORK_DIR=$HOME/nfwork packages/build-android-libs.sh            # arm64-v8a armeabi-v7a x86_64
ABIS="arm64-v8a" WORK_DIR=$HOME/nfwork packages/build-android-libs.sh
```

The script downloads the sources, builds every library with the NDK (API 24,
`c++_shared`, 16 KB page alignment), packs reproducible `tar.xz` archives and
rewrites `index.json`.

`ONLY="sdl2 imgui" packages/build-android-libs.sh` rebuilds a subset and keeps
the other index entries.

When `SDL3_VERSION` changes, replace the Java files in
`feature/runner/src/main/java/org/libsdl/app/` with the ones from the same SDL
release (`android-project/app/src/main/java/org/libsdl/app/`). SDL checks at
start-up that the Java glue and the native library have the same version.

SDL2 and SDL3 both define `org.libsdl.app.SDLActivity`, so SDL2's glue is moved
to `org.libsdl.sdl2` (`feature/runner/src/main/java/org/libsdl/sdl2/`) and the
script renames the JNI symbols in `libSDL2.so` to match. Apply the same rename
when updating `SDL2_VERSION`.

### Python tools (Meson, Cython)

`meson` and `cython` are architecture-independent packages (`all/`) holding the runnable
source trees from the PyPI tarballs (`share/meson/meson.py`, `share/cython/cython.py`).
Termux has no package for either, so they depend on Termux's `python` and declare their
entry script in `build.tools`, which the build systems read. Rebuild them alone with
`ONLY="meson cython" packages/build-android-libs.sh` (no NDK work is done for them).

### Python for WebAssembly (python-wasi)

Web exports of programs with Cython modules contain Python itself. `python-wasi` is CPython's
release tag (checked against `PYTHON_WASI_COMMIT`) cross-compiled with a pinned
[wasi-sdk](https://github.com/WebAssembly/wasi-sdk) release: the headers and one static library
with the interpreter, its C extension modules and the standard library, which
`python-wasi/freeze_stdlib.py` turns into frozen modules, so an exported program needs no
files. Left out are modules that WASI cannot run (sockets, threads, processes, `asyncio`),
`zlib`, tests, GUIs and developer tools. The build makes the same archive every time.

Rebuild it alone with `ONLY=python-wasi packages/build-android-libs.sh` (about 3 minutes, no
NDK needed). To update, change `PYTHON_WASI_VERSION` and `PYTHON_WASI_COMMIT`, and
`WASI_SDK_VERSION` with its checksums when `Tools/wasm/wasi` in CPython asks for another one.
To try the result, `WebPythonHostExportTest` in `core/usecases` exports both Cython examples
with it.

### Slint (Rust)

Slint is a Rust library with a C++ API, so its step needs `rustup`: the script installs the
pinned toolchain (`RUST_VERSION`) with the three Android targets, clones Slint's release tag
(checked against `SLINT_COMMIT`) and fetches its crates with `cargo fetch --locked`, which
checks each crate against the SHA-256 in Slint's `Cargo.lock`. The build itself runs offline.

Slint's own Android support (`android-activity`) draws with Skia, which needs prebuilt Skia
binaries (not reproducible, and built against a newer NDK's libc++) or a very long Skia build.
NativeForge drops that backend from `slint-cpp` (a two-line patch in `fetch_slint`) and uses
Slint's software renderer through a custom platform instead: `slint_nativeforge.h` copies the
rendered pixels to an SDL3 window and turns SDL events into Slint events. Only the changed
parts of the screen are redrawn.

Each ABI adds about 4.3 MB (library) and 1.3 MB (compiler) of `.tar.xz` to the APK.

#### License

Slint is available under GPL-3.0-only, the Slint Royalty-free License 2.0 or a commercial
license, at the user's choice. NativeForge redistributes it under **GPL-3.0-only**, which is
compatible with NativeForge's GPL-3.0-or-later. Programs written with NativeForge may use
Slint under any of the three licenses: GPLv3 for free software, or the Royalty-free License
for proprietary desktop, mobile and web apps, which asks for Slint's attribution (the
`AboutSlint` widget or a "Made with Slint" badge; the dashboard example shows "Made with
Slint" in its footer). The license texts and the list of Rust crates inside the binaries
(`CRATES.txt`) are in the package's `share/licenses/slint/`. `slint_nativeforge.h` is Zlib,
like the other files NativeForge copies into exported apps.

## Format

```json
{
  "schemaVersion": 1,
  "packages": [
    {
      "name": "sdl3",
      "version": "3.4.22",
      "description": "Simple DirectMedia Layer 3 (Android backend)",
      "architecture": "aarch64",
      "depends": [],
      "downloadUrl": "asset:packages/aarch64/sdl3-3.4.22.tar.xz",
      "sha256": "…",
      "format": "tar.xz",
      "target": "isolated",
      "build": {
        "includeDirs": ["include"],
        "libDirs": ["lib"],
        "linkLibraries": ["SDL3"],
        "runtimeLibraries": ["lib/libSDL3.so"]
      }
    }
  ]
}
```

* `downloadUrl` may be `https://…` or a path relative to the index URL; `asset:<path>`
  (a file inside the IDE APK) is only accepted in the bundled index. Plain `http://`
  entries are ignored.
* `architecture` uses Debian names: `aarch64`, `arm`, `x86_64`, `i686` (or `all`).
* `target: "isolated"` installs into `files/android-libs/<name>/`, which is also
  added to `CMAKE_PREFIX_PATH`, so ship `lib/cmake/<Name>/<Name>Config.cmake`
  for `find_package()` support.
* `linkLibraries` that the package's `libDirs` contain are linked by file path (`lib<name>.so`
  when it has a soname, else `lib<name>.a`), also when a project or Makefile says `-l<name>`:
  clang's config file puts the toolchain folder first on the search path, and it holds Termux's
  own copies of some libraries (ncurses, zlib), which exported apps do not contain. Other names
  stay `-l<name>` and must be Android system libraries. Shared libraries must have a soname equal
  to their file name and be listed in `runtimeLibraries`. `BundledLibrariesTest` (core/packages)
  checks all of this for every bundled archive and ABI.
* `linkFlags` are added to the final link (raylib needs `-Wl,--wrap=fopen`, which
  cannot be recorded in a static archive).
* `runtimeLibraries` are preloaded before the program and bundled into exported APKs.
* `generators` are programs from the package that the built-in build runs before compiling, once
  per project file ending in `.<inputExtension>`: `{"inputExtension": "slint", "program": "bin/slint-compiler",
  "arguments": ["{input}", "-o", "{output}", "--depfile", "{depfile}"], "output": "{name}.h"}`.
  Outputs go to `build/<type>/generated/`, which is on the include path. `program` must be inside the
  package; a `{depfile}` lets the build skip the step while nothing the output depends on changed.

## Bundled packages

| Package | Kind | Notes |
| --- | --- | --- |
| sdl3, sdl3-image, sdl3-ttf, sdl3-mixer | shared | satellites depend on sdl3 and are preloaded after it |
| sdl2, sdl2-image, sdl2-ttf, sdl2-mixer | shared | SDL 2.32 for older code; JNI glue relocated to `org.libsdl.sdl2` |
| imgui | static | Dear ImGui core and backends for SDL2/SDL3, SDL renderer, OpenGL ES 3, Vulkan, Android |
| lvgl | static | LVGL 9.6 on the SDL2 driver (depends on sdl2), widgets demo, `lv_nativeforge.h` for a full screen display (sharp at the screen's own resolution with `LV_NATIVEFORGE_SCALE_PIXELS`, or in dp scaled up), touch, keyboard and `lv_nativeforge_font()` (Montserrat at any dp size); configuration in `packages/lvgl/lv_conf.h` |
| vulkan | headers + stub | Vulkan headers from the NDK and a `libvulkan.so` link stub |
| raylib, raygui | static / header | raylib links with `-Wl,--wrap=fopen`; `libraylib.a` also carries a `__real_fopen` fallback |
| sfml | shared | SFML 3.1: graphics, window, audio, network, system. Mbed TLS and libssh2 (TLS and SFTP in network), HarfBuzz and SheenBidi (text shaping in graphics), FreeType, Ogg/Vorbis and FLAC are linked in statically; SFML's own patch scripts (`tools/*/Patch*.cmake`) configure Mbed TLS and SheenBidi as SFML's bundled build would |
| box2d, box3d, lua | static | Box2D 3 has a C API (`b2CreateWorld`, ids instead of pointers; Box2D 2.4 code needs porting) and uses scalar math on armeabi-v7a; Box3D 0.1 is an alpha C API, SIMD off on armeabi-v7a; Lua 5.5 |
| slint | shared + compiler | Slint 1.19 (C++ API): `libslint_cpp.so` with the software renderer and no windowing backend, its headers in `include/slint/`, and `bin/slint-compiler` built for Android, which the built-in build runs on every `.slint` file of the project (`generators` in the index) so `app.slint` becomes `app.h` on the phone. `slint_nativeforge.h` (`packages/slint/`) registers a Slint platform on SDL3 (depends on sdl3); `find_package(Slint)` and `slint_target_sources()` work in CMake projects. Built from the release tag with Rust; see below |
| allegro | shared | Allegro 5.2.11 on its SDL2 backend (depends on sdl2, runs in the SDL2 host): `liballegro.so` and one library per add-on (primitives, image, font, ttf, audio, acodec, color, memfile, main), with libpng, libjpeg-turbo, FreeType, Ogg/Vorbis, FLAC and minimp3 linked in statically. Allegro's own Android port needs its Java activity, so `fetch_allegro` patches the CMake files to leave it out when `ALLEGRO_SDL` is on, and `allegro5/allegro.h` includes `SDL_main.h` on Android so `main(int argc, char **argv)` becomes `SDL_main`. A third patch makes the SDL joystick driver ignore events while the joystick is not installed and events for joysticks it did not open (SDL reports Android's accelerometer as a joystick, which crashed every program in its first `al_wait_for_event()`; still needed in 5.2.11, whose rewritten driver reads through a NULL joystick instead). `find_package(Allegro)` (targets `Allegro::allegro`, `Allegro::allegro_primitives`...) and the `allegro*-5` pkg-config files work. Generated files Debian removes from the tarball come from the upstream tag; libpng comes from its git tag because Ubuntu's orig tarball is older than its security fixes |
| sqlite3 | static | SQLite 3 with FTS5, R*Tree, JSON and math functions; `find_package(SQLite3)` works through CMake's own module. The amalgamation is generated from the canonical sources with the host `cc` (SQLite's configure builds its own jimsh, so no Tcl) |
| flecs | static | flecs 4.2 entity-component-system: `libflecs.a` built from the release's single-file distribution (`distr/flecs.c`) with every default addon, asserts on; the C++ API is header-only (C++17). Links `-ldl` for flecs' module loader. Desktop builds use `find_package(flecs CONFIG)` |
| ncursesw | static | ncurses 6.6 with wide characters (`-lncursesw`, panel, menu and form). No terminfo database: `xterm-256color`, `xterm`, `vt100`, `linux` and `dumb` are compiled in (`--with-fallbacks`, generated with `tic`/`infocmp` built from the same sources), so text UIs also run in exported apps |
| mbedtls | static | Mbed TLS 3.6 (LTS): TLS 1.3 and 1.2, X.509, AES-GCM, SHA-2, HMAC, HKDF and elliptic curves, with threads on and the self tests off. `find_package(MbedTLS)` and `MbedTLS::mbedtls` work in CMake projects |
| whisper | static | whisper.cpp 1.9: speech to text on the processor, in 99 languages, with ggml inside (`<whisper.h>`, `find_package(whisper)`). No model is included: the program brings one, from 31 MB. On arm64 the kernels are in it twice, for every phone and for those with half precision and dot products, and `packages/whisper/nf_kernels.c` chooses when the program runs. `packages/whisper/cancel.patch` lets a run stop while it listens |
| android-bridge | shared | NativeForge's own library (`packages/android-bridge/`, zlib license): Android's Java-only APIs as C functions (`<nf/android.h>`) and a C++17 wrapper (`<nf/android.hpp>`): dialogs, file picker, speech and dictation, notifications, location, fingerprint, vibration, clipboard, battery, torch, sharing, permissions, shared storage and its volumes, APK files, installed apps, secrets sealed by the Android Keystore, downloads over HTTPS, the status and navigation bars. Its Kotlin side is `feature/runner/.../bridge/`, in the IDE and in exported apps; `BridgeSignaturesTest` compares both. For graphical programs: in a console program every call answers `NF_UNAVAILABLE`. CMake: `find_package(android-bridge CONFIG)` and `nf::android`. Bump `ANDROID_BRIDGE_VERSION` when it changes |
| native-app-glue, opengles | static / headers | raw NativeActivity + EGL/GLES programs |
| glm, nlohmann-json, entt, stb, miniaudio | header-only | one archive for every ABI (`architecture: all`); EnTT 4 needs C++20; `stb_sprintf.h` comes from stb's `deprecated/` folder, where stb moved it |

A project lists packages in `nativeforge.json` (`packages`), edited from
More › Libraries in the editor. Dependencies (`depends`) are installed and linked
automatically; static archives are linked dependents first.

When an app update ships a rebuilt archive (new `sha256`), installed copies are
reinstalled automatically at start-up and before builds, because build metadata
such as `linkFlags` is recorded at install time.

## Next packages

bgfx (needs its shader compiler, `shaderc`, built for the host too), SDL3_net,
physfs, enet. Add a build step and an index entry in `build-android-libs.sh`.
