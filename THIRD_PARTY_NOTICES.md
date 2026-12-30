# Third-party notices

NativeForge itself is under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)),
with an additional permission for the EPL-2.0 libraries below ([LICENSE.exception](LICENSE.exception))
and an exception for the files it copies into exported programs ([LICENSE.runtime](LICENSE.runtime)).

This file is written by `tools/licenses.py update` from
[components.json](app/src/main/assets/legal/components.json); edit that one. The license texts are in
[app/src/main/assets/legal/texts](app/src/main/assets/legal/texts), and the app shows them in
Settings > About > Licenses.

## The app

| Component | License | Notes |
| --- | --- | --- |
| [NativeForge runtime](https://github.com/DeuzivanViana/NativeForge) | Zlib | The files NativeForge copies into exported apps, web pages and Android Studio projects, under the runtime exception (LICENSE.runtime) |
| [Kotlin, coroutines and serialization](https://github.com/JetBrains/kotlin) | Apache-2.0 | Language runtime and libraries, with the JetBrains annotations |
| [AndroidX and Jetpack Compose](https://github.com/androidx/androidx) | Apache-2.0 | User interface and platform libraries, with the Material icons |
| [JSpecify](https://github.com/jspecify/jspecify) | Apache-2.0 | Annotations used by AndroidX and coroutines |
| [Termux terminal-view and terminal-emulator](https://github.com/termux/termux-app) | Apache-2.0 | Terminal; its termux.c (v0.118.1, unchanged) is compiled here |
| [libandroid-spawn](https://github.com/termux/termux-packages) 0.3 | BSD-2-Clause | posix_spawn from Android, as packaged by Termux; compiled here for the downloaded CMake and ccache |
| [SDL 3 and SDL 2 Java glue](https://github.com/libsdl-org/SDL) | Zlib | org.libsdl.app, and the SDL 2 one relocated to org.libsdl.sdl2 |
| [Sora Editor](https://github.com/Rosemoe/sora-editor) | LGPL-2.1-or-later | Code editor widget and its TextMate support |
| [TM4E](https://github.com/eclipse-tm4e/tm4e) | EPL-2.0 | TextMate engine inside Sora Editor's language-textmate; combined with NativeForge under the additional permission in LICENSE.exception |
| [Eclipse JDT annotations](https://github.com/eclipse-jdt/eclipse.jdt.core) | EPL-2.0 | Null annotations used by TM4E, under the same additional permission |
| [Joni](https://github.com/jruby/joni) | MIT | Regular expressions of the syntax highlighter |
| [JCodings](https://github.com/jruby/jcodings) | MIT | Text encodings for Joni |
| [SnakeYAML Engine](https://bitbucket.org/snakeyaml/snakeyaml-engine) | Apache-2.0 | YAML parser used by TM4E |
| [Gson and Error Prone annotations](https://github.com/google/gson) | Apache-2.0 | JSON parser used by TM4E |
| [apksig](https://android.googlesource.com/platform/tools/apksig/) | Apache-2.0 | APK signing |
| [Bouncy Castle](https://www.bouncycastle.org/) | MIT | Signing certificates and keystores |
| [Apache Commons Compress, IO, Lang and Codec](https://commons.apache.org/) | Apache-2.0 | Package extraction |
| [XZ for Java](https://tukaani.org/xz/java.html) | 0BSD | Package extraction |
| [JGit](https://www.eclipse.org/jgit/) | BSD-3-Clause | Git client (Eclipse Distribution License 1.0) |
| [JavaEWAH](https://github.com/lemire/javaewah) | Apache-2.0 | Git bitmaps, used by JGit |
| [SLF4J](https://www.slf4j.org/) | MIT | Logging facade used by JGit, with its no-op binding |
| [ZXing core](https://github.com/zxing/zxing) | Apache-2.0 | QR code of the remote access address |
| [Material icon paths](https://github.com/google/material-design-icons) | Apache-2.0 | Icons of the web IDE, the remote access notification and the home screen widget |
| [Flight Helmet model](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/main/Models/FlightHelmet) | CC0-1.0 | From Khronos' glTF Sample Assets, with smaller textures (tools/make-flight-helmet.py); used by the "Textured 3D model" example |
| [OpenCV people detector weights](https://github.com/opencv/opencv) | Apache-2.0 | Trained on the Daimler data set; in the Vigil example |

## Syntax highlighting and themes

| Component | License | Notes |
| --- | --- | --- |
| [TextMate grammars](https://github.com/shikijs/textmate-grammars-themes) | MIT, Apache-2.0 and TextMate bundle licenses | From the tm-grammars 1.32.22 npm package (VS Code and others, listed in the text); some patterns rewritten for Joni by tools/textmate-joni-compat.py, // comments added to assembly for ARM, embedded languages limited to the bundled ones, a malformed XML comment rule repaired. Meson comes from mesonbuild/vscode-meson; the Ninja and GLSL grammars were written for NativeForge |
| [Editor themes](https://github.com/shikijs/textmate-grammars-themes) | MIT and Apache-2.0 | From the tm-themes 1.12.12 npm package; also the colors of the matching app themes. nativeforge-black.json is One Dark Pro with black backgrounds; short #RGB colors are written out as #RRGGBB |
| [Core Theme](https://github.com/DeuzivanViana/core-theme) 1.0.0 | GPL-3.0 | All 44 themes, also the colors of the matching app themes; indent guide colors repeated under the key names Sora Editor reads |

## Remote web IDE

| Component | License | Notes |
| --- | --- | --- |
| [CodeMirror 6 and Lezer](https://codemirror.net/) | MIT | Editor of the remote web IDE, with style-mod, w3c-keyname, crelt and find-cluster-break; files copied unchanged from npm by core/remote/web/vendor.sh |
| [xterm.js](https://xtermjs.org/) 6.0.0 | MIT | Terminal of the remote web IDE, with its fit add-on |

## Libraries for your programs

| Component | License | Notes |
| --- | --- | --- |
| [SDL 3](https://github.com/libsdl-org/SDL) 3.4.22 | Zlib |  |
| [SDL3_image](https://github.com/libsdl-org/SDL_image) 3.4.10 | Zlib | With stb_image inside (public domain or MIT) |
| [SDL3_ttf](https://github.com/libsdl-org/SDL_ttf) 3.2.2 | Zlib, FTL | With FreeType inside (FreeType License) |
| [SDL3_mixer](https://github.com/libsdl-org/SDL_mixer) 3.2.6 | Zlib | With stb_vorbis and dr_libs inside (public domain or MIT) |
| [SDL 2](https://github.com/libsdl-org/SDL/tree/SDL2) 2.32.10 | Zlib |  |
| [SDL2_image](https://github.com/libsdl-org/SDL_image/tree/SDL2) 2.8.12 | Zlib | With stb_image inside (public domain or MIT) |
| [SDL2_ttf](https://github.com/libsdl-org/SDL_ttf/tree/SDL2) 2.24.0 | Zlib, FTL | With FreeType inside (FreeType License) |
| [SDL2_mixer](https://github.com/libsdl-org/SDL_mixer/tree/SDL2) 2.8.2 | Zlib | With stb_vorbis, dr_libs and minimp3 inside (public domain, MIT or CC0) |
| [raylib](https://github.com/raysan5/raylib) 6.2 | Zlib |  |
| [raygui](https://github.com/raysan5/raygui) 5.0 | Zlib |  |
| [SFML](https://www.sfml-dev.org/) 3.1.0 | Zlib, FTL, MIT, BSD-3-Clause, Apache-2.0 | With FreeType, HarfBuzz, SheenBidi, libogg, libvorbis, FLAC, Mbed TLS, libssh2, miniaudio and stb_image inside |
| [Allegro 5](https://liballeg.org/) 5.2.11.3 | Zlib, FTL, BSD-3-Clause, IJG, libpng, CC0-1.0 | On its SDL2 backend; with libpng, libjpeg-turbo, FreeType, libogg, libvorbis, FLAC and minimp3 inside |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.93.1 | MIT |  |
| [LVGL](https://lvgl.io/) 9.6.0 | MIT, OFL-1.1, Zlib, Apache-2.0, BSD-2-Clause | With LodePNG, TJpgDec, AnimatedGIF, the QR Code generator, code128 and stb_truetype inside, the Montserrat font, Font Awesome symbols and lv_nativeforge (Zlib) |
| [Slint](https://slint.dev/) 1.19.1 | GPL-3.0-only OR LicenseRef-Slint-Royalty-free-2.0 OR LicenseRef-Slint-Software-3.0 | NativeForge redistributes it under GPL-3.0-only. C++ runtime with the Inter font (OFL-1.1), slint-compiler, the Rust crates in CRATES.txt and slint_nativeforge.h (Zlib) |
| [Box2D](https://box2d.org/) 3.2.0 | MIT |  |
| [Box3D](https://github.com/erincatto/box3d) 0.1.0 | MIT |  |
| [flecs](https://github.com/SanderMertens/flecs) 4.2.0 | MIT |  |
| [EnTT](https://github.com/skypjack/entt) 4.0.0 | MIT |  |
| [GLM](https://github.com/g-truc/glm) 1.0.3 | MIT | MIT or the Happy Bunny License |
| [JSON for Modern C++](https://github.com/nlohmann/json) 3.12.0 | MIT |  |
| [Lua](https://www.lua.org/) 5.5.1 | MIT |  |
| [SQLite](https://sqlite.org/) 3.55.0 | Public domain |  |
| [ncurses](https://invisible-island.net/ncurses/) 6.6 | MIT (X11 style) |  |
| [miniaudio](https://miniaud.io/) 0.11.26 | Public domain or MIT-0 |  |
| [stb](https://github.com/nothings/stb) 2025 | Public domain or MIT |  |
| [android_native_app_glue](https://developer.android.com/ndk) ndk-r27c | Apache-2.0 | From the Android NDK r27c |
| [EGL and OpenGL ES headers](https://github.com/KhronosGroup/OpenGL-Registry) ndk-r27c | MIT, Apache-2.0 | From the Android NDK r27c |
| [Vulkan headers](https://github.com/KhronosGroup/Vulkan-Headers) ndk-r27c | Apache-2.0 OR MIT | From the Android NDK r27c |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.8 | Apache-2.0 OR GPL-2.0-or-later | TLS 1.3 and cryptography |
| [whisper.cpp](https://github.com/ggml-org/whisper.cpp) 1.9.6 | MIT | Speech to text, with ggml and llamafile's matrix multiplication |
| [android-bridge](https://github.com/DeuzivanViana/NativeForge/tree/main/packages/android-bridge) 1.4.0 | Zlib | Android's Java APIs for C and C++, written for NativeForge |
| [Meson](https://mesonbuild.com/) 1.12.1 | Apache-2.0 | Build tool; not part of the programs it builds |
| [Cython](https://cython.org/) 3.3.2 | Apache-2.0 | Compiler for Python code; the C it writes may be used under any license |
| [CPython for WebAssembly](https://www.python.org/) 3.14.9 | PSF-2.0, MIT, BSD-2-Clause | Linked into web exports of Cython programs, with expat, libmpdec and HACL* inside |

## Downloaded when you ask for it

| Component | License | Notes |
| --- | --- | --- |
| [LLVM: clang, lld, libc++, clangd, clang-format and clang-tidy](https://llvm.org/) | Apache-2.0 WITH LLVM-exception | Compiler and editor tools; libc++ is copied into exported C++ programs |
| [wasi-libc](https://github.com/WebAssembly/wasi-libc) | MIT, BSD-2-Clause, Apache-2.0 WITH LLVM-exception | C library linked into web exports |
| [Other Termux packages](https://github.com/termux/termux-packages) | Per package | CMake, Ninja, Make, bash, coreutils, nano, curl, Python and the libraries you add. Each package installs its license under share/doc in the terminal |

The libraries for your programs are in `app/bundled-packages/`, built from each project's sources by
`packages/build-android-libs.sh`; each archive also has its license files under `share/licenses/`.
