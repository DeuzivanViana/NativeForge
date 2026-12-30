# NativeForge

An Android IDE for C and C++ that compiles **on the device**: write code with
clangd completion and live errors, build it with clang and CMake, Make or Ninja
(or the built-in build), run console programs in a real terminal or graphical
programs full screen (OpenGL ES, Vulkan, raylib, SFML, SDL2, SDL3, Dear ImGui, LVGL, Slint), and export any program
as a standalone APK with its own name, package id and version. It works with a
touch screen or with a physical keyboard and mouse, using VS Code shortcuts.

> Status: **0.17.0**. See [docs/ROADMAP.md](docs/ROADMAP.md) for what works today
> and what comes next, and [docs/FDROID.md](docs/FDROID.md) for the F-Droid status.

<p align="center"><img src="docs/icon.png" width="96" alt="NativeForge icon"></p>

**[Documentation](https://deuzivanviana.github.io/NativeForge/docs.html)**
([Português](https://deuzivanviana.github.io/NativeForge/docs-pt.html)): how to write a project, with every library,
complete examples and the Android API for C and C++. It is also
[one text file](https://deuzivanviana.github.io/NativeForge/nativeforge-docs.md) to give to an AI assistant.

## Screenshots

### Editor and projects

<p align="center">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/01_editor.jpg" width="24%" alt="Editor with syntax colours, shortcut and symbol bars">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/02_explorer.jpg" width="24%" alt="Explorer: the files of a multi-file project">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/03_projects.jpg" width="24%" alt="Projects with language, build system and libraries">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/04_new_project.jpg" width="24%" alt="New project: name, location and console templates">
</p>

### Templates, libraries and packages

<p align="center">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/05_new_project_examples.jpg" width="24%" alt="New project: example projects that combine several libraries">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/06_new_project_options.jpg" width="24%" alt="New project: language, standard and build system">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/07_project_libraries.jpg" width="24%" alt="Project libraries: link any number of libraries">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/08_packages.jpg" width="24%" alt="Packages: Android and Termux libraries">
</p>

### Assets, export and settings

<p align="center">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/09_model_viewer.jpg" width="24%" alt="Asset viewer: glTF model of a pilot's helmet with its textures, and the menu of surface views">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/10_export.jpg" width="24%" alt="Export: app name, package id, version, icon and display">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/11_export_signing.jpg" width="24%" alt="Export: permissions, APK or App Bundle and signing key">
  <img src="fastlane/metadata/android/en-US/images/phoneScreenshots/12_settings.jpg" width="24%" alt="Settings: app and editor themes, font size and editor options">
</p>

### Remote access from a computer's browser

The same IDE on a computer, connected to the phone over Wi-Fi: editor, explorer
and build output, with the graphical program streamed from the phone.

<p align="center">
  <img src="docs/screenshots/remote-particles.png" width="49%" alt="Particles example (raylib + EnTT) running from the browser">
  <img src="docs/screenshots/remote-box3d.png" width="49%" alt="3D physics example (raylib + Box3D) running from the browser">
</p>

### Example: voxel sandbox (raylib + Box3D)

An endless block world made from noise as you walk: seas, beaches, forests and snowy peaks.
Walk, run, sneak, swim and fly with on-screen controls; break and place blocks, punch things
with your bare hand, and throw balls, crates, barrels, dominoes, tyres and bombs (which blow
craters) from a creative inventory. Box3D makes them roll, float and topple. One of the
example projects in New project, split into a few files.

<p align="center">
  <img src="docs/screenshots/voxel-sandbox.png" width="49%" alt="Voxel sandbox example: a beach with barrels, crates and a beach ball floating in the water, a tyre on the sand and the hotbar below">
  <img src="docs/screenshots/voxel-sandbox-peak.png" width="49%" alt="Voxel sandbox example: flying over a forest towards a snowy peak">
</p>

### More examples

More of the example projects in New project. The first five were built and run on a phone (Halo
in its demo mode); Strata, Spacemap and Seismo were captured at phone size from their desktop
builds, with sample data (Seismo simulates its sensors on a computer).

<table>
  <tr>
    <td align="center" width="25%"><img src="docs/screenshots/example-slint-dashboard.jpg" width="180" alt="Phone dashboard example: battery ring, CPU usage per core, memory, storage and thermal status"></td>
    <td align="center" width="25%"><img src="docs/screenshots/example-sdl3-inode.jpg" width="180" alt="Inode example: the file manager listing a project folder, with tabs for its two panes and a floating bar"></td>
    <td align="center" width="25%"><img src="docs/screenshots/example-raylib-netscan.jpg" width="180" alt="NetSpecter example: radar and the list of devices found on the Wi-Fi network"></td>
    <td align="center" width="25%"><img src="docs/screenshots/example-sdl3-tagshell.jpg" width="180" alt="TagShell example: details of a MIFARE Classic NFC tag that was just read"></td>
  </tr>
  <tr>
    <td align="center" valign="top"><b>Phone dashboard</b><br>Slint + SDL3: battery, CPU, memory, storage and temperatures</td>
    <td align="center" valign="top"><b>Inode</b><br>SDL3: two-pane file manager with archives, search and a recycle bin</td>
    <td align="center" valign="top"><b>NetSpecter</b><br>raylib: finds and identifies devices on your Wi-Fi</td>
    <td align="center" valign="top"><b>TagShell</b><br>SDL3 + JNI: reads, writes and edits NFC tags</td>
  </tr>
  <tr>
    <td align="center" width="25%"><img src="docs/screenshots/example-raylib-bluetooth.jpg" width="180" alt="Halo example: list of nearby Bluetooth devices with signal strength, distance, address type and decoded tags"></td>
    <td align="center" width="25%"><img src="docs/screenshots/example-imgui-strata.jpg" width="180" alt="Strata example: an SQL query over the sample shop database and its result grid"></td>
    <td align="center" width="25%"><img src="docs/screenshots/example-sdl3-spacemap.jpg" width="180" alt="Spacemap example: treemap of the storage with a selected file and the folders by size"></td>
    <td align="center" width="25%"><img src="docs/screenshots/example-raylib-seismo.jpg" width="180" alt="Seismo example: oscilloscope of the accelerometer's three axes"></td>
  </tr>
  <tr>
    <td align="center" valign="top"><b>Halo</b><br>raylib + JNI: nearby Bluetooth devices, decoded</td>
    <td align="center" valign="top"><b>Strata</b><br>Dear ImGui: SQLite workbench with query plans</td>
    <td align="center" valign="top"><b>Spacemap</b><br>SDL3: what fills the storage, largest files and duplicates</td>
    <td align="center" valign="top"><b>Seismo</b><br>raylib: sensor oscilloscope, FFT, level and compass</td>
  </tr>
</table>

Also in New project, as complete developer tools: **Bitsmith** (ncurses: hashes, HMAC,
Base64, JWT, TOTP, UUIDs), **Tracer** (LVGL: DNS, ping, traceroute, ports, TLS
certificates, HTTP headers and whois) and **Quanta** (Cython compiled into a C program
with an embedded Python: exact calculator, factoring, primes and Braille plots).

**Pixelcam** (SDL3 and the NDK's Camera2 API) takes photos with the quality of a phone from
2002 to 2006: noise, wrong colors, halos and heavy JPEG compression.

## Features

| Area | What it does | Where |
| --- | --- | --- |
| Editor | Sora Editor with TextMate grammars for C, C++ and CMake, tabs, split editor, 94 app and editor themes, undo/redo, find and replace, shortcut and symbol bars | `feature/editor` |
| Code intelligence | clangd: completion (also after `.`, `->` and `::`), live errors and warnings, go to definition, find references, parameter hints, rename, symbol information; optional clang-tidy | `core/lsp`, `core/codeintel`, `app/.../intel` |
| Formatter | clang-format with a project `.clang-format` or a chosen style (LLVM, Google, Chromium, Mozilla, WebKit, Microsoft, GNU), optional format on save | `core/codeintel` |
| Keyboard and mouse | VS Code shortcuts (command palette, quick open, build, go to line, move lines, comment...), Ctrl+wheel zoom | `app/.../workspace/commands` |
| Asset viewer | Images (PNG, JPEG, WebP, GIF, BMP, TGA), sounds, fonts and 3D models (OBJ with MTL, STL, PLY, glTF/GLB) with textures and physically based materials, plus tools to examine them: material channels, UV checker, face sides, wireframe, X-ray, parts, camera presets, measurements | `core/assets`, `feature/assets` |
| Projects | Projects in NativeForge's storage, or in any folder of the phone or SD card, opened and built where they are (Open folder; the files stay visible to other apps); folders from cloud drives can be imported as a copy | `core/project`, `app/.../storage` |
| Explorer | Collapsible tree with file icons, new file/folder, rename, delete, add to .gitignore; Changes tab with staging, diffs, commit/amend, pull, push and git tools | `app/.../workspace` |
| Git | Clone over HTTPS (no submodules, hooks or symlinks); branches (create, switch, merge, delete), history with per-commit diffs and revert, staging, amend, undo last commit, stash, remotes, fetch/pull/push with upstream, tags, conflict resolution; sign-in per server, optionally remembered encrypted | `core/vcs` (JGit) |
| Settings | App theme (94 palettes), editor theme, font size, tab width, wrap, line numbers, terminal font, auto save, explorer swipe, git author | `app/.../settings` |
| Toolchain | clang/lld/cmake/ninja/make from the Termux repository, installed into the app | `core/toolchain`, `core/packages` |
| Builds | Four independent build systems: built-in (incremental, single folder), CMake (Ninja or Unix Makefiles generator), Make and Ninja. Imported projects are detected automatically; the program file is found or set in Build settings, and so is how many threads compile; CMake projects can use the presets of their `CMakePresets.json`, pick which target runs (app or unit tests) and run CTest | `core/build` |
| Packages | 29 bundled Android libraries (android-bridge for Android's own services, SDL3 and SDL2 + image/ttf/mixer, Dear ImGui, LVGL, Slint (with its compiler running on the phone), raylib + raygui, SFML, Allegro 5, Box2D, Box3D, Lua, SQLite, GLM, EnTT, flecs, JSON, stb, miniaudio, GLES, Vulkan), your own HTTPS package repositories (Settings), plus Termux libraries for console programs; any number per project | `core/packages`, `packages/` |
| Terminal | Termux terminal emulator with a PTY, extra keys bar | `feature/terminal` |
| Graphics | NativeActivity host + native shim (raylib, SFML, OpenGL ES) and SDLActivity hosts for SDL3 and SDL2 | `feature/runner` |
| Templates | Console, raylib, SDL3, SDL2, Dear ImGui, LVGL, Slint, SFML, Allegro, OpenGL ES and Vulkan, in C or C++ (C libraries are used from C++ through their `extern "C"` headers), with the built-in build, CMake or a Makefile; example projects sized from the screen: 2D physics (raylib + Box2D), 3D physics (raylib + Box3D), textured 3D model (raylib + glTF), voxel sandbox (raylib + Box3D), LVGL widgets demo, to-do list and calculator, OpenGL ES cube (SDL3 + GLM), touch synthesizer (SDL3 audio), snake game (SDL3), chess against the CPU in a clean architecture (Nightfile), finger painting (raylib + raygui), particles (raylib + EnTT), phone dashboard (Slint + JNI), Lua console, SQLite to-do list and JSON address book; complete tools: file manager (Inode), video editor (Kortavo), security camera with an optional ESP32 (Vigil), Wi-Fi network scanner (NetSpecter), NFC toolkit (TagShell), crypto and encoding bench (Bitsmith), SQLite workbench (Strata), disk space map (Spacemap), sensor lab (Seismo), network diagnostics (Tracer), Bluetooth scanner (Halo) and exact calculator in Cython (Quanta) | `core/project` |
| Remote access | Use the IDE from a computer's browser on the same Wi-Fi or VPN, with the app's look: projects, explorer, split editor with clangd, search and replace, git, command palette, build and run, problems, terminals, and graphical programs streamed as video with keyboard, mouse and touch sent back. HTTPS with a certificate made on the phone, one-time pairing codes, local networks only; keeps running with the screen off and stops when idle | `core/remote`, `app/.../remote` |
| Export | APK or Android App Bundle (AAB) for Google Play from a prebuilt runtime template (binary or proto manifest patched on the device), libraries and the project's `assets/`, custom icon, target API (with warnings), orientation, full screen, keep screen on, release or debug; signed with apksig using the device key or your own keystore (create, or import JKS/PKCS#12/BKS, back up). Console programs also export to the web: clang builds them for WebAssembly (WASI) and they run in any browser from one self-contained `index.html` with a terminal | `core/export`, `app/.../signing`, `runtime-template` |

## Building

Requirements: JDK 17+, Android SDK (API 35) and NDK `27.2.12479018`.

```bash
./gradlew test                # JVM unit tests for every core module
./gradlew :app:assembleArm64Debug  # IDE APK for arm64 phones (embeds the runtime template APK)
./gradlew :app:assembleArmDebug    # the same for 32-bit ARM phones (x86_64: assembleX86_64Debug)
```

CI (GitHub Actions):

| Workflow | When | What |
| --- | --- | --- |
| `android.yml` | every push to `main` and every pull request | unit tests, then the arm64-v8a APK and the armeabi-v7a APK, each a workflow artifact as soon as it is built |
| `libs-from-source.yml` | pull requests that touch `packages/`, or by hand | rebuilds every bundled library from its pinned sources and compares with the committed index |
| `release.yml` | a `v*` tag | libraries from source, tests, one release APK per architecture (arm64-v8a first, then armeabi-v7a; signed when the `RELEASE_*` secrets are set), GitHub release with the changelog |

To publish a version: bump `versionCode`/`versionName` in `app/build.gradle.kts`,
add `fastlane/metadata/android/*/changelogs/<versionCode>.txt`, merge, and push
a tag such as `v0.7.2`.

The bundled libraries in `app/bundled-packages/` are rebuilt with
`packages/build-android-libs.sh`; every source file it downloads is checked
against `packages/sources.sha256`.

Optional: `-Pnativeforge.packageIndexUrl=<url>` points the IDE at an index of
Android-targeted libraries (see [packages/README.md](packages/README.md)).

## Project layout

```
app/                 IDE application: screens, view models, dependency wiring
runtime-template/    Minimal app that hosts exported programs (patched on export)
core/common          Outcome/NfError, process runner, logging, dispatchers   (JVM)
core/project         Project model, nativeforge.json, templates, LaunchSpec  (JVM)
core/toolchain       ABI, on-device layout, clang toolchain                  (JVM)
core/build           Build systems, executor, diagnostics parser             (JVM)
core/packages        Package sources, resolver, installer                    (JVM)
core/export          Binary manifest patcher, APK assembler, signing         (JVM)
core/vcs             Git client (JGit): clone, branches, history, sync       (JVM)
core/lsp             JSON-RPC and Language Server Protocol client             (JVM)
core/codeintel       clangd session, compile database, clang-format          (JVM)
core/assets          Asset kinds, 3D models and materials, TGA                (JVM)
core/remote          Remote web IDE: HTTPS/WebSocket server and web UI        (JVM)
core/ui              Compose theme and shared components
feature/editor       Code editor (Sora + TextMate)
feature/terminal     Console activity (Termux terminal-view)
feature/runner       Graphical program hosts + native shim
feature/assets       Asset viewer (images, audio, OpenGL ES model viewer)
build-logic/         Gradle convention plugins
```

Read [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) before adding a feature: it lists
the extension points (new build system, package source, runtime host, template).
[docs/SECURITY.md](docs/SECURITY.md) explains what the IDE protects against.

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| Ctrl+Shift+P, F1 | Command palette |
| Ctrl+P | Quick open a file |
| Ctrl+S | Save |
| Ctrl+Shift+B, F7 / F5 | Build / Run |
| Ctrl+F, Ctrl+H, F3 | Find, replace, find next |
| Ctrl+G | Go to line |
| Ctrl+Space | Suggestions |
| F12, F2, Ctrl+Shift+I | Go to definition, rename, symbol information |
| Shift+Alt+F | Format document |
| Ctrl+/ | Toggle comment |
| Alt+Up/Down, Shift+Alt+Down, Ctrl+Shift+K | Move line, duplicate line, delete line |
| Ctrl+Tab, Ctrl+PageDown/PageUp, Ctrl+W, Ctrl+N | Next/previous tab, close tab, new file |
| Ctrl+\\, Ctrl+2 | Split editor, focus the other editor |
| Ctrl+B, Ctrl+J, Ctrl+` | Explorer, output panel, terminal |
| Ctrl+=, Ctrl+-, Ctrl+wheel | Font size |
| Ctrl+, | Settings |

## Toolchain and privacy

The app does not include a compiler. When you tap Install on the home screen,
it explains what will be downloaded and asks first; then it downloads clang,
lld, CMake, Ninja and Make from the [Termux](https://termux.dev) package
repository into its own storage. Git clone, fetch, pull and push talk to the
server you give. Android's "Files and media" permission is asked only when you open
or create a project in a folder outside the app, and NativeForge only reads
the folders you open. The camera, location and Bluetooth are only asked for by programs that
use them (such as the Pixelcam and Halo examples), never by the IDE. There are no ads, analytics or trackers.

## Contributing

Issues and pull requests are welcome. Notes for AI coding assistants are in
[CLAUDE.md](CLAUDE.md) (also read through [AGENTS.md](AGENTS.md)). Keep code and comments in English, add a
JVM test for logic in `core/*`, and run `./gradlew test :app:assembleArm64Debug`
before sending a change.

## License

NativeForge is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version. See [LICENSE](LICENSE), and [LICENSE.exception](LICENSE.exception) for
the additional permission that lets it include two EPL-2.0 libraries.

Third-party components keep their own licenses, listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and, with their texts, in the app
under Settings › About › Licenses. What the app stores and sends is in its
[privacy text](app/src/main/assets/legal/privacy.md). Both are also on
[the project's page](https://deuzivanviana.github.io/NativeForge/). Programs you write and export
with NativeForge are yours; the runtime template, program hosts and project files that
exported apps and Android Studio projects include are also offered under the zlib license (see
[LICENSE.runtime](LICENSE.runtime)), so exported programs can use any license.
