# Third-party notices

| Component | Use | License |
| --- | --- | --- |
| [Sora Editor](https://github.com/Rosemoe/sora-editor) | Code editor widget | LGPL-2.1 |
| [Termux terminal-view / terminal-emulator](https://github.com/termux/termux-app) | Terminal emulator and view; its `termux.c` (v0.118.1, unchanged) is compiled here | Apache-2.0 |
| TextMate grammars for C, C++ and C++ macros ([microsoft/vscode](https://github.com/microsoft/vscode)), some patterns rewritten for Joni by `tools/textmate-joni-compat.py` | Syntax highlighting | MIT |
| TextMate grammar for CMake ([twxs/vs.language.cmake](https://github.com/twxs/vs.language.cmake)) | Syntax highlighting | MIT |
| TextMate grammars for JSON, JSON with comments, Makefile, Markdown (code blocks limited to the bundled languages), shell, INI, XML, diff and Python ([microsoft/vscode](https://github.com/microsoft/vscode)), some patterns rewritten for Joni by `tools/textmate-joni-compat.py`, and the XML grammar's malformed `<%--` comment rule repaired (tm4e rejects it) | Syntax highlighting | MIT |
| TextMate grammars for Lua, Java, JavaScript, HTML, CSS, Dockerfile, Rust, HLSL, SQL and batch files ([microsoft/vscode](https://github.com/microsoft/vscode)), some patterns rewritten for Joni by `tools/textmate-joni-compat.py`; Markdown code blocks for these and the other bundled languages added | Syntax highlighting | MIT |
| TextMate grammar for x86-64 assembly ([13xforever/x86_64-assembly-vscode](https://github.com/13xforever/x86_64-assembly-vscode)), with `//` line comments added for ARM | Syntax highlighting | MIT |
| TextMate grammars for Kotlin ([fwcd/vscode-kotlin](https://github.com/fwcd/vscode-kotlin)), Zig ([ziglang/vscode-zig](https://github.com/ziglang/vscode-zig)), WGSL ([PolyMeilex/vscode-wgsl](https://github.com/PolyMeilex/vscode-wgsl)) and Protocol Buffers ([zxh0/vscode-proto3](https://github.com/zxh0/vscode-proto3)) | Syntax highlighting | MIT |
| TextMate grammar for LLVM IR ([llvm/llvm-project](https://github.com/llvm/llvm-project), `llvm/utils/vscode`) | Syntax highlighting | Apache-2.0 WITH LLVM-exception |
| TextMate grammar for Meson ([mesonbuild/vscode-meson](https://github.com/mesonbuild/vscode-meson), commit `55958a5`) | Syntax highlighting | Apache-2.0 |
| TextMate grammars for YAML and TOML ([textmate/yaml.tmbundle](https://github.com/textmate/yaml.tmbundle), [textmate/toml.tmbundle](https://github.com/textmate/toml.tmbundle)) | Syntax highlighting | TextMate bundle license ("Permission to copy, use, modify, sell and distribute this software is granted") |
| Editor themes via [tm-themes](https://github.com/shikijs/textmate-grammars-themes): One Dark Pro, One Light, Dracula/Dracula Soft, Monokai, Nord, Tokyo Night, Catppuccin Mocha/Macchiato/Frappé/Latte, Gruvbox Dark Medium/Hard/Soft, Gruvbox Light Medium, GitHub Dark/Dark Dimmed/Dark High Contrast/Light, Solarized Dark/Light, Ayu Dark/Mirage, Night Owl/Night Owl Light, Dark+ and Light+ (VS Code), Rosé Pine/Rosé Pine Moon/Rosé Pine Dawn, Kanagawa Wave/Dragon, Everforest Dark/Light, Horizon, Houston, Andromeda (`andromeeda`), LaserWave, Poimandres, Synthwave '84, Vitesse Dark/Black/Light, Vesper | Editor themes and the colors of the matching app themes (`nativeforge-black.json` is One Dark Pro with black backgrounds; short `#RGB` colors are written out as `#RRGGBB`) | MIT (each theme's own copyright holders) |
| Material Theme, Material Theme Ocean/Darker/Lighter/Palenight via tm-themes ([material-theme/vsc-material-theme](https://github.com/material-theme/vsc-material-theme)) | Editor theme and app theme colors | Apache-2.0 |
| [Nanquim Theme](https://github.com/DeuzivanViana/Nanquim-Theme) 1.5.0, all 32 variants (`nanquim*.json`; indent guide colors repeated under the key names sora-editor reads) | Editor themes and the colors of the matching app themes | GPL-3.0 |
| [apksig](https://android.googlesource.com/platform/tools/apksig/) | APK signing | Apache-2.0 |
| [Bouncy Castle](https://www.bouncycastle.org/) | Signing certificate generation | MIT |
| [Apache Commons Compress](https://commons.apache.org/proper/commons-compress/) and [XZ for Java](https://tukaani.org/xz/java.html) | Package extraction | Apache-2.0 / 0BSD |
| [SDL 3](https://github.com/libsdl-org/SDL) 3.4.22, native library and `org.libsdl.app` Java glue (`feature/runner/src/main/java`) | Bundled Android library, SDL3 program host | Zlib |
| [SDL 2](https://github.com/libsdl-org/SDL/tree/SDL2) 2.32.10, native library and Java glue relocated to `org.libsdl.sdl2` (`feature/runner/src/main/java/org/libsdl/sdl2`) | Bundled Android library, SDL2 program host | Zlib |
| [SDL2_image](https://github.com/libsdl-org/SDL_image/tree/SDL2) 2.8.12, [SDL2_ttf](https://github.com/libsdl-org/SDL_ttf/tree/SDL2) 2.24.0, [SDL2_mixer](https://github.com/libsdl-org/SDL_mixer/tree/SDL2) 2.8.2 (with stb_image, stb_vorbis, dr_libs, [minimp3](https://github.com/lieff/minimp3) inside) | Bundled Android libraries | Zlib (bundled decoders: public domain / MIT / CC0) |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.93.1 | Bundled Android library | MIT |
| Vulkan headers (from Android NDK r27c, [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers)) | Bundled Android headers | Apache-2.0 / MIT |
| [raylib](https://github.com/raysan5/raylib) 6.2 | Bundled Android library | Zlib |
| [SFML](https://github.com/SFML/SFML) 3.1.0 | Bundled Android library | Zlib |
| [Mbed TLS](https://www.trustedfirmware.org/projects/mbed-tls/) 3.6.8 and [libssh2](https://libssh2.org/) 1.11.1 (inside SFML network) | TLS and SFTP | Apache-2.0 (Mbed TLS); BSD-3-Clause (libssh2) |
| [HarfBuzz](https://harfbuzz.github.io/) 15.2.0 and [SheenBidi](https://github.com/Tehreer/SheenBidi) 3.1.0 (inside SFML graphics) | Text shaping, bidirectional text | MIT (HarfBuzz); Apache-2.0 (SheenBidi) |
| [FreeType](https://freetype.org/) 2.15.0 (inside SFML graphics) | Font rendering | FreeType License (FTL) |
| [libogg](https://xiph.org/ogg/) 1.3.6, [libvorbis](https://xiph.org/vorbis/) 1.3.7, [FLAC](https://xiph.org/flac/) 1.5.0 (inside SFML audio) | Audio decoding | BSD-3-Clause |
| [miniaudio](https://github.com/mackron/miniaudio) and [stb_image](https://github.com/nothings/stb) (inside SFML) | Audio output, image loading | Public domain / MIT-0 |
| `android_native_app_glue` from the Android NDK r27c | Bundled Android library | Apache-2.0 |
| [SDL_image](https://github.com/libsdl-org/SDL_image) 3.4.10, [SDL_ttf](https://github.com/libsdl-org/SDL_ttf) 3.2.2, [SDL_mixer](https://github.com/libsdl-org/SDL_mixer) 3.2.6 (with stb_image, stb_vorbis, dr_libs inside) | Bundled Android libraries | Zlib (bundled decoders: public domain / MIT) |
| [Box2D](https://box2d.org/) 3.2.0 | Bundled Android library | MIT |
| [LVGL](https://lvgl.io/) 9.6.0 with its widgets demo, and the libraries inside it that the build enables: LodePNG (Zlib), TJpgDec (TJpgDec license, permissive), AnimatedGIF (Apache-2.0), QR Code generator (MIT), code128 (BSD-2-Clause), Tiny TTF from stb_truetype (MIT or Unlicense); fonts Montserrat and Font Awesome symbols | Bundled Android library | MIT; fonts SIL OFL 1.1 |
| `lv_nativeforge` (`packages/lvgl/`), LVGL setup for Android shipped in the `lvgl` package | Bundled Android library | Zlib |
| [Box3D](https://github.com/erincatto/box3d) 0.1.0 | Bundled Android library | MIT |
| [Slint](https://slint.dev/) 1.19.1: C++ runtime (`libslint_cpp.so`, with the Inter font as fallback) and `slint-compiler`, with the Rust crates listed in the package's `share/licenses/slint/CRATES.txt` (MIT, Apache-2.0, BSD, ISC, Zlib, Unicode-3.0 and similar permissive licenses) | Bundled Android library | GPL-3.0-only as redistributed by NativeForge (Slint is GPL-3.0-only OR Slint Royalty-free 2.0 OR Slint commercial, at the user's choice); Inter: SIL OFL 1.1 |
| `slint_nativeforge.h` (`packages/slint/`), Slint platform on SDL3 shipped in the `slint` package | Bundled Android library | Zlib |
| [Allegro](https://liballeg.org/) 5.2.11.3 on its SDL2 backend: core and the primitives, image, font, ttf, audio, acodec, color, memfile and main add-ons, with [libpng](http://www.libpng.org/pub/png/libpng.html) 1.6.59, [libjpeg-turbo](https://libjpeg-turbo.org/) 3.2.1, FreeType 2.15.0, libogg 1.3.6, libvorbis 1.3.7, FLAC 1.5.0 and [minimp3](https://github.com/lieff/minimp3) inside | Bundled Android library | Zlib (Allegro); libpng License; IJG and BSD-3-Clause (libjpeg-turbo); FTL; BSD-3-Clause (Xiph); CC0 (minimp3) |
| [JGit](https://www.eclipse.org/jgit/) 5.13.5 | Git client | EDL-1.0 (BSD-3-Clause) |
| [JavaEWAH](https://github.com/lemire/javaewah) (JGit dependency) | Git bitmaps | Apache-2.0 |
| [SLF4J](https://www.slf4j.org/) 1.7.36 API and no-op binding | Logging facade used by JGit | MIT |
| [Lua](https://www.lua.org/) 5.5.1 | Bundled Android library | MIT |
| [SQLite](https://sqlite.org/) 3.55.0 | Bundled Android library | Public domain |
| [ncurses](https://invisible-island.net/ncurses/) 6.6 (ncursesw, panelw, menuw, formw) | Bundled Android library | MIT (X11 style) |
| [raygui](https://github.com/raysan5/raygui) 5.0 | Bundled header-only library | Zlib |
| [GLM](https://github.com/g-truc/glm) 1.0.3 | Bundled header-only library | MIT (or the Happy Bunny License) |
| [JSON for Modern C++](https://github.com/nlohmann/json) 3.12.0 | Bundled header-only library | MIT |
| [EnTT](https://github.com/skypjack/entt) 4.0.0 | Bundled header-only library | MIT |
| [flecs](https://github.com/SanderMertens/flecs) 4.2.0 | Bundled Android library | MIT |
| [stb](https://github.com/nothings/stb) and [miniaudio](https://miniaud.io/) 0.11.26 | Bundled header-only libraries | Public domain / MIT(-0) |
| [Meson](https://mesonbuild.com/) 1.12.1 and [Cython](https://cython.org/) 3.3.2 (source trees from PyPI, run with Termux's Python) | Bundled build tools: Meson projects, Cython sources | Apache-2.0 |
| [CPython](https://www.python.org/) 3.14.9 built for WebAssembly, with its bundled expat, libmpdec and HACL* | Bundled `python-wasi` package, linked into web exports of Cython programs | PSF-2.0, MIT, BSD-2-Clause |
| EGL, OpenGL ES and KHR headers from the Android NDK r27c (Khronos Group) | Bundled `opengles` package | Khronos (MIT-style) / Apache-2.0 |
| clangd, clang-format and clang-tidy ([LLVM](https://llvm.org/), from the Termux `clang` package, downloaded at run time) | Code intelligence and formatting | Apache-2.0 WITH LLVM-exception |
| [Flight Helmet](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/FlightHelmet) from Khronos' glTF Sample Assets, with smaller textures (`tools/make-flight-helmet.py`) | Model of the "Textured 3D model" example | CC0-1.0 |
| Packages downloaded at run time from the [Termux repository](https://github.com/termux/termux-packages) | Toolchain and libraries | Per package |

Grammar and theme JSON files were taken from the `tm-grammars` 1.32.22 and
`tm-themes` 1.12.12 npm packages, except Meson (from its repository) and Ninja
(`ninja.tmLanguage.json`, written for NativeForge).

The Android libraries in `app/bundled-packages/` are built from the
Ubuntu source packages of each project (Box3D, LVGL, Slint and libpng from their git tags, commits checked; Slint's Rust crates from crates.io, checked against its `Cargo.lock`) by `packages/build-android-libs.sh`.
Each archive ships the project's license file under `share/licenses/`.
| [CodeMirror 6](https://codemirror.net/) (state, view, language, commands, autocomplete, lint, search, lang-cpp, streamparser, legacy-modes for CMake, shell, YAML, TOML, properties, XML, JSON, diff and Python) and [Lezer](https://lezer.codemirror.net/) (common, highlight, lr, cpp), with style-mod, w3c-keyname, crelt and find-cluster-break; files copied unchanged from npm by `core/remote/web/vendor.sh` | Editor of the remote web IDE (browser) | MIT |
| [xterm.js](https://xtermjs.org/) 6.0.0 and its fit add-on | Terminal of the remote web IDE (browser) | MIT |
| [ZXing core](https://github.com/zxing/zxing) 3.5.3 | QR code of the remote access address | Apache-2.0 |
| Material icon paths ([material-design-icons](https://github.com/google/material-design-icons)) in the web IDE, the remote access notification and the home screen widget | Icons | Apache-2.0 |
