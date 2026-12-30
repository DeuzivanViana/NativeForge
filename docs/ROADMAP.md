# Roadmap

## Unreleased

* **Export to Android Studio.** Export > "Android Studio project" writes a zip with a Gradle project that builds the same app
  on a computer, in Android Studio or with `./gradlew`: APKs for arm64-v8a, armeabi-v7a and x86_64, one with all three, and
  the app bundle. It carries the project's code, its export settings, the program hosts and NativeForge's compiler options,
  and downloads the bundled libraries by their SHA-256. Works with every build system (Make and Ninja need Linux, macOS or
  WSL). The signing key stays on the phone. Not carried: Termux packages and Cython. CI builds exported examples and
  compares them with NativeForge's own APKs.
* **Documentation for writing projects.** The website has a documentation tab, in English and Portuguese: project layout,
  every key of `nativeforge.json`, runtimes, libraries, files, permissions, complete examples and the android-bridge
  headers. The same guide is one Markdown file to hand to an AI assistant. Lists come from the code and CI compiles the examples.
* **Choose how many threads compile.** Builds already compiled several files at once, as many as the cores and the free
  memory allowed. "Compile threads" in Build settings keeps that as Auto, or fixes a number up to one per core
  (`buildJobs` in `nativeforge.json`), for every build system, exports and CTest or Meson tests.
* **New example: Kortavo, a video editor.** `sdl3-kortavo` (C++20, SDL3 + OpenGL ES 3 + the NDK's MediaCodec): a timeline with
  layers of videos, photos, texts, vector shapes, effects and music; formats from 9:16 to 21:9; cut, trim, speed, keyframes
  with curves for every number, shapes that draw themselves and repeat, texts that arrive by words or letters, 30 transitions,
  effects, 14 filters, masks, green screen, voice-over and beats; a neutral look, dark and light; captions written from
  what is said by whisper.cpp on the phone, with an English translation, any other language through the clipboard, SRT and
  WebVTT, and words that light up; export up to 4K in H.264 or H.265. Fourteen layers behind small interfaces, with tests that drive the screens without a window, and
  `docs/` that say where each new thing goes. The speech model is a file the user downloads once (31 to 547 MB). Not tried
  yet on a real phone.
* **New library: whisper.cpp 1.9.** `whisper`, static, about 0.8 MB per architecture: speech to text without a network,
  for any program. On arm64 it uses half precision and dot products where the phone has them.
* **New example: Vigil, a security camera.** `sdl3-vigil` (C++20, SDL3 + Mbed TLS): the phone watches with its camera, tells
  people, movement, new lights and a covered lens apart, records only then (H.264, from four seconds before), and serves a
  web panel over HTTPS with the live picture, recordings, charts and settings. An ESP32 can connect and take over the
  analysis with the same detector (`firmware/vigil_esp32`, for the Arduino IDE), and an Arduino can add a heat sensor and a
  buzzer; without them the phone does everything itself. One-time login codes, pinned certificates, encrypted recordings
  with the key in the Android Keystore. Sensitivity "Max" also records faint shadows, such as through a hole. Its
  `docs/` describe architecture, detection, protocol and security, and tests cover
  both ends of the protocol. Not tried yet with a real ESP32.
* **New library: Mbed TLS 3.6.** `mbedtls`, static, about 0.7 MB per architecture: TLS 1.3 and cryptography for any program.
* **Kortavo, third stage.** Reverse for videos and sound, a stabilizer that follows the camera, volume leveling, and scopes for
  light and colors. A tap on the head of the playhead leaves a red mark that clips snap to, buttons beside Play go from cut
  to cut, and Delete is always in reach. Auto captions download their model inside the app, checked by its SHA-256, and begin
  with the language of the phone. A more compact look with a soft sage color, a new home screen with + in the bottom bar, and
  the status bar and navigation buttons stay. The preview is no longer black after a split; decoders, thumbnails, closing
  and saving each have threads of their own, and thumbnails are kept on disk.
* **Kortavo, fourth stage, and its new name.** The video editor was called FreeCut before. Effects are a stack now: 70 of them in ten
  groups with a search, up to eight on a clip, each with settings that keyframes can move, a color and a stretch of its own.
  Texts and shapes turn into outlines whose points can be moved, added, curved and rounded, with several contours and
  keyframes. The preview reads small copies of large videos while the export reads the originals, and a decoder that fails
  while playing is replaced instead of leaving a still picture. The home screen has equal cards, formats to begin with, and a
  round + that rises above the bar.
* **android-bridge 1.4: downloads and system bars.** `nf_download` fetches a file over HTTPS with progress, and
  `nf_system_bars` shows or hides the status and navigation bars with icons that fit the colour behind them.
* **android-bridge 1.3: secrets.** `nf/secret.h` seals keys and passwords with the Android Keystore.
* **Thin scroll bars that follow the theme.** The editor drew a 10 dp wide light grey block on every theme. Its bars, and
  the one of the build output, are now a 3 dp line, dark on dark themes and light on light ones. The editor's still
  drag from the same area as before, and get stronger while dragged.
* **The Inode example was rebuilt to keep growing.** `sdl3-inode` keeps its black and amber look, now with rounded
  shapes, its own icons, tabs, a side panel and action sheets. New: a recycle bin, search by name, pattern and
  contents, making ZIP files (with its own DEFLATE encoder, ZIP64 included), checksums, bookmarks, back and forward,
  storage volumes with their free space, and what an APK is before installing it. The code is in nine layers behind
  small interfaces, with tests that drive the screens without a window, and `docs/ARCHITECTURE.md` in the project says
  how to add an action, a viewer, an archive format or a new kind of place, and what comes next. It now also builds
  for 32-bit phones.
* **Inode has more of what experts expect.** Renaming many files at once with a preview, a text editor with undo and
  redo, the installed apps (open, save the APK, look inside, uninstall), thumbnails of pictures and app icons in the
  list, and checksums compared with the one in the clipboard.
* **android-bridge 1.2: installed apps and the keyboard.** `nf/package.h` lists the apps on the phone with their APK
  files and icons, opens them, shows their system page and asks to uninstall them; `nf_keyboard_height()` in
  `nf/device.h` says how much of the window the on-screen keyboard covers. The export screen has the permission to see
  every app, "Installed apps".
* **android-bridge 1.1: storage and packages.** `nf/storage.h` asks for access to the whole shared storage the way each
  Android version wants, lists the volumes (SD cards, USB drives) and tells the gallery about changed files.
  `nf/package.h` reads the name, icon, version and SDK levels of an APK and opens the installer. The export screen has
  the permission for that, "Install apps".
* **Fixed:** exports kept using the runtime template of an earlier build of the same version, so exported programs could
  miss what they were built for (Inode's Allow button did nothing). The template is now taken again after every update
  of the app.
* **Each project can have its own tab width.** New projects follow the one from Settings. "Tab width" in the
  workspace menu, or a tap on "Spaces: 4" in the status bar, gives the open project another (`tabWidth` in
  `nativeforge.json`) and, if wanted, converts the code that is already there. Typing, formatting and the browser
  IDE use it.
* **Fixed:** converting a project's indentation damaged the accents of files that are not UTF-8. They now stay as
  they are.
* **Fixed:** saving, replacing in or renaming a symbol in a file that is not UTF-8 (older C code is often Latin-1)
  replaced its accents for good. Such files now show their accents and keep their encoding, in the app and in the
  browser IDE.
* **Fixed in the browser IDE:** files with Windows line endings counted as edited and were rewritten by every build;
  a project showed the build of another one and stayed on "Building…"; and so did a page that lost its connection
  during a build.
* **Long actions answer the tap at once and say what they do.** Export showed nothing until the first source file was
  compiled: opening (or making) the signing key, saving and checking the libraries were silent, and a parallel build
  only reported a file when it was done. Exports, builds and installs now show from the first frame the step, the
  time, the compiler's own counter and file (`[7/23] Building CXX object…`), package versions, bytes, speed and time
  left, and how far a package is unpacked. An export and the toolchain download can be cancelled, and a failed export
  lists the compiler's errors. Creating, copying, packing and deleting projects, cleaning, Git lists, references,
  rename and format say so when they take longer than a moment.
* **New example: Nightfile, chess against the CPU.** `sdl3-chess` (C++20, SDL3 + SDL3_image + SDL3_ttf): eight
  levels, clocks, premoves, hints, take back and a slim dark look, with its own pieces and sounds. The project is
  also a study of SOLID and Clean Code: layers behind interfaces, 57 unit tests that play games without a window,
  and a page on where that organisation pays off and what it costs.
* **Licenses and privacy in the app.** Settings › About shows, without a network, NativeForge's license (the GPL),
  the licenses of everything it uses with their texts, and what it stores and sends. The license gained an
  additional permission for TM4E, the editor's highlighting engine, whose EPL-2.0 would otherwise conflict with
  the GPL ([LICENSE.exception](../LICENSE.exception)). The same list makes a small web page (`site/`).
* **Exported apps carry the notices of their libraries**, as `assets/THIRD_PARTY_LICENSES.txt` in APKs and app
  bundles and `THIRD_PARTY_LICENSES.txt` in web exports; the Export screen can also save them. It warns when a
  library sets terms for the whole app: Slint, GPL and LGPL ones.
* **Exported apps are ready for phones with 16 KB memory pages**, which Google Play requires in updates from
  February 2027 on. The terminal's native library, part of every exported app, was the only one that was not.
  Export an app again to get it. The Export screen now names a library of the project that is not ready, and CI
  checks every APK and runs the tests on an emulator with 16 KB pages too.
* **NativeForge builds on phones with 16 KB memory pages.** CMake and ccache did not start there, because of a
  Termux library for 4 KB pages; NativeForge now puts its own build of it in place.
* **NativeForge targets a current Android API.** It targets API 36 instead of 28 and, on Android 10 and newer, starts
  the compiler and the programs you build through the system's linker, as Termux from Google Play does. Android no
  longer warns that the app was built for an older version. On Android 11 and newer, projects in folders of the phone
  need "All files access"; until it is on, the home screen says so and opens the switch. Programs
  linked with `-static` no longer run inside the IDE on Android 10 and newer.
* **Tested on Android 8, 10, 11 and 16.** Every change now installs the compiler, builds and runs programs, exports,
  installs and opens an app, and uses git on emulators with these versions, and a check refuses Java
  methods that Android 8 lacks.
* **Builds go on without ccache where it crashes.** Every compile used to fail then. The build says that it
  goes without the cache, and a tool that Android stops now gets a line that says why.
* **Fixed:** the Export screen showed no default icon on Android 8 to 12.
* **Choose the Android API of exported apps.** Export › Package has a Target API list, from Android 9 (API 28)
  to Android 16 (API 36). The default is now 36, which Google Play requires; it was always 35 before. The screen
  warns when the choice matters: refused by Google Play, "built for an older version of Android" on install,
  limited shared storage, drawing behind the system bars, body sensors. On Android 16 the Back key still reaches
  the program and tablets still follow the chosen orientation. Existing projects move to 36 at their next export.
* **Fixed:** turning remote access off, or listing terminals, could fail when the last connection or terminal
  closed at the same moment.
* **Core themes.** The 44 themes of [Core Theme](https://github.com/DeuzivanViana/core-theme), formerly Nanquim
  Theme, each as an editor theme and a matching app theme: Core, Black and ten tinted backgrounds, ten black palettes
  (Onyx, Aurora, Sakura, Ember...) and the IR, Blood (red) and Abyss (ocean blue) families without italics. A Nanquim
  theme chosen in an earlier build stays chosen under its new name. 94 themes in total.
* **Cloned projects cannot write outside themselves when opened.** Flags in `nativeforge.json`, a `.clangd`
  file or a planted `compile_commands.json` could make clangd write to any of the IDE's files before the user
  trusted the project; clangd now gets only harmless flags until then. The confirmation shows hidden characters,
  targets and long flags, and target names and links that lead out of the project are refused.
* **New look for code suggestions.** Each suggestion is one line in the code font: a small tile with the
  kind, the name with the typed letters in color, dimmed parameters, and the type at the right, or the
  header when accepting it adds an `#include`. More suggestions fit, long signatures no longer wrap
  over several lines, and the list no longer jumps while clangd answers.
* **New library: android-bridge.** Android's Java-only services from C and C++, with no JNI code and
  nothing to set up, in SDL3, SDL2, raylib, SFML and other graphical programs and in exported apps:
  dialogs (message, text, list, date, time), the system's file picker, reading aloud and dictation,
  notifications, location, fingerprint or screen lock, vibration, clipboard, battery, network, torch,
  brightness, dark theme, links, sharing and permissions. `#include <nf/android.h>` or
  `<nf/android.hpp>`; answers arrive as events with `nf_poll_event()`.
* **New example: Fieldbook, a field journal.** `sdl3-fieldbook` (C++, SDL3) uses every part of
  android-bridge: dictated notes with place and photo, read aloud, pinned and locked.
* Exports have two new permission switches: Notifications, and Fingerprint and face. The IDE declares
  vibration and biometrics so programs run inside it can use them.
* **Remote access with the app's current look.** The browser IDE has a new projects page (icons, colors,
  languages, libraries, branch; search, sort, clone, duplicate, appearance, read-only, download as zip)
  and a new workspace: side bar, search and replace in the project, source control (stage, commit,
  branches, history, diffs, pull, push), split editor, command palette (F1), colored build output with
  links to the code, choice of the program to run, clean build, find references and rename symbol, and
  previews of pictures, sound, fonts and binary files. It also adapts to phone-sized windows.
* Fixed: in the browser, a program kept running after leaving its project and showed up in the next one.
  Closing or switching projects now ends it, in the console and on the streamed screen.
* **Security of remote access.** Fixed: a file written through a link to a missing file could land outside
  the project; wrong codes typed by a stranger cancelled the owner's pairing code. Sessions end after 30
  days, expired ones lose their connections, and requests from other servers on the phone are refused.
* **3D models with textures and materials.** The model viewer now shows glTF/GLB, OBJ (with its MTL)
  and PLY as their authors made them: base color, normal, roughness, metallic, occlusion and
  emission maps, transparency, glass, cutouts and vertex colors, under studio light. Textures are
  looked for next to the model even when the file has the paths of another computer.
* **Tools to examine models**, in four menus. View: each channel of the material alone, clay,
  UV checker, face sides (finds inverted faces), X-ray, wireframe, grid and bounding box.
  Scene: six camera sides, parallel lines, auto-rotate, Z axis up, light angle, brightness and
  background. Parts: hide or isolate each part. Info: size, area, volume, open edges (for 3D
  printing), and textures with the missing ones marked. Two fingers now also move the model.
* Fixed: on Xiaomi phones the navigation bar was white under the file viewer with a dark theme. The bars
  of the viewer, the web preview, the workspace menu, the widget setup, the terminal and SDL programs
  that are not full screen now follow the app, not the phone's light or dark mode.
* The viewer needs OpenGL ES 3. STL files open with Z up, as the programs that write them do.
* Fixed: glTF nodes that mirror or scale unevenly had wrong lighting; triangle strips and fans were
  not shown; OBJ texture seams showed as edges.
* **New example: Textured 3D model.** `raylib-textured-model` (C, raylib) loads a pilot's helmet with
  95,000 triangles and six materials and shows it with a short physically based shader. Templates can
  now bring binary files.
* **New example: Pixelcam, an old phone's camera.** `sdl3-pixelcam` (C, SDL3) reads Android's camera
  with the NDK's Camera2 API and puts each frame through the lens, sensor, processing, JPEG and
  screen of a phone from 2002 to 2006, live and in the photos it saves. Four phones to choose from.
* The IDE declares the camera permission so programs run inside it can ask for it. Only a program
  that uses the camera shows the question.

## 0.17.0 — CMake presets, new project menu, Python in web exports, smarter indentation

* **Examples ordered by complexity.** New project lists the complete tools and games first (Inode, Voxel
  sandbox, NetSpecter, TagShell...) and the short library demos last, also in the browser IDE.
* **CMake presets.** CMake projects with a `CMakePresets.json` (or `CMakeUserPresets.json`) can be
  configured with one of its presets: Build settings › CMake preset, and another one for release
  builds. Cloned and opened projects get their debug and release presets on their own. The
  compiler, sysroot and libraries stay NativeForge's and are joined with the preset's flags, so
  the project's CMake files need no change; `$env{NATIVEFORGE}` tells a preset it runs here. "Run
  tests" uses the preset of the project's test presets when the chosen one does not build them.
* Fixed: cloning or opening a project with a `CMakePresets.json` failed with "Could not import …: null".
  Android refused a regular expression of the presets reader that the JVM of the tests accepts; CI now
  compiles every pattern with Android's engine (ICU).
* Fixed: a clone or copy that could not become a project stayed as an invisible folder, so trying again
  said the project already existed. It is now deleted, and clones left behind by earlier versions
  appear in the project list. Messages give the cause instead of "null".
* Fixed: the Inode example did not compile with C++ libraries that do not include `<unistd.h>`
  on their own.
* **New project menu.** The ⋮ menu inside a project had grown to more than twenty lines. It is now
  a sheet at the bottom of the screen: a command search, four large buttons (go to file, find and
  replace, search in project, new file) and the rest in groups (Code, Build and run, View, Tools)
  with icons, in two columns or four on wide screens. Split editor, output panel and read-only
  show whether they are on.
* **The output panel makes room for the keyboard.** Opening the on-screen keyboard closes the
  panel, and a build started while typing closes the keyboard, so the code is not squeezed between
  both. Settings › Workspace › "Hide output while the keyboard is open" turns it off.
* Fixed: the Cython examples (Cython with Meson, and Quanta) could not be exported to the web.
  The web build compiled only the project's C files, so the first one had no program at all and
  the second stopped at `Python.h`. Web builds now run Cython on every `.pyx` file and link
  CPython 3.14 for WebAssembly with its standard library (new bundled package `python-wasi`,
  3.7 MB): the page and the `.wasm` file run Python with nothing to install or download.
* Web exports: programs can use `<termios.h>`, the terminal size (`TIOCGWINSZ`) and
  `sigaction()`; `isatty()` is now true in the page, so programs show their colors and prompts,
  and printed lines appear at once. Pages with modules over 4 MB are compressed.
* Fixed: the tab width in Settings did not reach new lines. Enter always indented by 4 spaces,
  because the TextMate language keeps its own width and nothing set it. Enter, Tab, Shift+Tab,
  snippets and folding now follow the setting, also in files already open.
* Fixed: new projects were always written with 4 spaces per indentation step. The sources of every
  template and example now use the tab width from Settings, also when the project is created from
  the browser IDE. For projects that already exist, "Convert project indentation to the tab width"
  (command search) changes every source file at once, after asking. Arguments aligned under a
  bracket stay aligned.
* Fixed: Backspace in a line's indentation deleted one space at a time. It now goes back to the
  previous tab stop, so it undoes one Tab, and on a blank line it takes one step instead of the
  whole line.
* Fixed: syntax colors could stop after some lines and stay plain to the end of the file. The
  highlighter gives up on a line after two seconds; on a slow or busy phone the first C++ file
  could reach that while the grammar was still being compiled, and the half-read line colored
  everything below it. Such a line is now done again, and a line that fails is shown plain
  without affecting the others (`SteadyTokenizer`).
* Fixed: Enter and Tab put spaces in Makefiles, which make rejects. Makefiles get tabs, and files
  already indented with tabs keep them (also in the browser IDE). The status bar shows which.
* Fixed: the `\` key of the symbol row typed `\|`; Tab with a selection replaced it with spaces;
  "Libraries ready" was shown after an install that failed.
* **Indentation while typing C and C++** (`SmartIndent`). Enter after `public:`, `private:`,
  `protected:`, `case` and `default:` indents what follows; the labels themselves line up with
  their class or with the `case` above. Enter between `{}` opens the block, the body of an `if`,
  `for` or `while` without braces is indented and the next line goes back, and `}` lines up with
  its block. Brackets in strings and comments do not count. Python blocks and Makefile rules are
  indented too.
* Closing brackets and quotes that the editor inserted are typed over instead of doubled, and
  Backspace between an empty pair removes both.
* New: "Convert file indentation to the tab width" in the command palette, a button that
  decreases the indentation, and a `class` snippet. Snippets follow the line's indentation.
* "Format document" without a `.clang-format` puts `public:` at the class's column at every tab
  width; LLVM's style left it half a step in with 4 spaces.
* Security and stability review of the critical parts (packages, remote access, signing keys,
  clangd, project files). Fixed:
  * Remote access froze when a browser stopped reading (a laptop that went to sleep): the build,
    the terminals, the idle stop and the Stop button waited for it forever. Such a browser is now
    dropped after 15 seconds, a slow TLS handshake after 20, and Stop no longer waits.
  * Remote access stopped answering for good, while still shown as on, after one failed `accept`.
  * `pkg upgrade` failed with "Text file busy", or crashed the running shell or clangd, because it
    wrote into programs in use. Hard-linked programs lost their execute permission.
  * A library whose reinstall or removal was interrupted still looked installed.
  * A package index could name folders and files outside the package.
  * The key that signs exported apps could be lost (app killed during the first export) or made
    twice (two exports at once). Deleting a key with a full disk closed the app.
  * A clangd that hung was never ended and kept its memory.
  * A huge `nativeforge.json` in a cloned project is refused instead of read into memory.

## 0.16.1 — Meson and Cython, colored build output, more syntax colors, fixes

* Fixed: the first file opened after the app starts had no syntax colors until the project was
  opened again. Since grammars load when a file needs them, the editor applied its theme before
  the grammar registry existed, so the registry never got the theme. It is now created first.
* Fixed: the Meson Cython example ran but showed no output. Programs in the terminal and the
  remote IDE console were started with a bare `argv[0]`, so an embedded Python had an empty
  `sys.executable` and sent `print()` to logcat. Programs now get their full path as `argv[0]`.
* Fixed: Meson could not set up projects with android_native_app_glue or SFML (the OpenGL ES,
  Vulkan and SFML examples): "Compiler ... cannot compile programs". The forced NativeActivity
  entry point (`-Wl,-u,ANativeActivity_onCreate`) was in the native file's link arguments, so
  Meson's compiler check linked the glue's entry point, which needs the program's `android_main`.
  It now goes to the program's own `shared_library()` through the native file property
  `nativeforge_entry_link_args`, which new projects' meson.build reads. A meson.build that does
  not read it still gets the flag in the link arguments, as before.
* Fixed: Meson could not set up full-screen (NativeActivity) projects such as Voxel Sandbox:
  "Executables created by c compiler ... are not runnable". Meson runs a test program linked
  with Android's graphics libraries, and the system's libunwindstack got Termux's `liblzma.so`
  (`cannot locate symbol "CrcGenerateTable"`). A new library conflicts module
  (`LibraryConflicts`) finds the library names that Termux's prefix and Android share, and
  preloads the system copy when that cannot affect Termux's own programs (another soname, no
  common symbols). Build steps of every build system, test runs and console runs now use it,
  so programs can use libraries from both Termux and NativeForge's packages; a program that
  links Termux's copy keeps it.
* **Colored build and program output.** The output panel now shows the ANSI colors that tools
  and programs print (basic, bright, 256 and RGB colors, bold, faint, italic, underline,
  inverse), as on a desktop terminal. The built-in build asks clang for colored diagnostics and
  CMake builds turn on `CMAKE_COLOR_DIAGNOSTICS` with `CLICOLOR_FORCE=1`, so clang errors, Ninja
  `FAILED:` lines and CMake's Makefile progress keep their colors. Parsers (Problems tab, export
  errors, remote IDE log) read the same lines with the colors stripped. Plain Makefile and
  `build.ninja` projects are left without forced colors, since their rules may read the
  compiler's output. Colors are mapped to a readable set for dark and light themes. A project
  can turn compiler colors off with `-fdiagnostics-color=never` in its compiler flags (built-in
  build) or the CMake option `CMAKE_COLOR_DIAGNOSTICS=OFF`.
* New example **Exact calculator in Cython (Quanta)** (C + Cython, console, CMake): five `.pyx`
  modules compiled to C and linked into a C program that embeds Python and registers them as
  built-in modules; C calls the `cdef public` API, Cython calls back into C for the clock and
  Ctrl-C. Exact fractions and big integers, user functions, integrals, roots and derivatives on
  expressions compiled to typed trees that run without the GIL, factoring (Miller-Rabin,
  Pollard-Brent, p-1, Baillie-PSW), a segmented prime sieve, Braille plots and a benchmark of
  interpreted Python against untyped and typed Cython. The C side is a line editor with live
  colouring, completion and history. The first build downloads `python` from the Termux
  repository and uses the bundled `cython` package (pip cannot reach its certificates on the
  phone); no change to the IDE. Templates can now name such
  packages (`ProjectTemplate.downloadedPackages`), shown as "Downloads" in New project.
* **Meson projects.** NativeForge detects `meson.build`, offers Meson for new projects and
  builds with `meson setup` + Ninja, with packages, flags and the toolchain passed in a native
  file. Meson 1.12.1 and Cython 3.3.2 ship as pinned, architecture-independent packages that run
  on Termux's Python. Build settings take a target, a program to run and `-D` options; "Choose
  program to run" and "Run tests" (`meson test`) work as for CMake.
* **Cython (Meson) example.** A Mandelbrot in Cython, compiled to a C program with an embedded
  Python, timing the Python loop against the typed one.
* **Read-only projects.** A project can be opened to view, build and run it without changing
  it: "Read-only" in the project card's menu or the workspace menu, or `"readOnly": true` in
  `nativeforge.json`. The editor, explorer, format, rename and replace in project leave the files
  alone, and the browser IDE opens them read-only; builds, git and the terminal still work.
* **Syntax colors for the languages around C and C++ code.** The editor now colors Lua,
  Meson (`meson.build`, `meson.options`), Ninja, assembly (`.s`, `.S`, `.asm`; ARM's `//`
  comments included), LLVM IR, GLSL's neighbours HLSL and WGSL, Rust, Zig, Java and Kotlin
  (JNI and Gradle files), JavaScript, HTML and CSS (web exports), Dockerfiles, SQL, Protocol
  Buffers, Windows batch files, and Cython sources (`.pyx`, `.pxd`) with the Python grammar.
  Markdown code blocks use them too. "Toggle comment" uses each language's own marker (`--`
  in Lua and SQL, `;` in LLVM IR, `REM` in batch files).
* **Grammars load when a file needs them.** The editor used to read every grammar (1.5 MB)
  on the main thread when it first opened; now opening a C file reads only the C grammar,
  and Markdown reads the languages its code blocks can use. This also fixes XML and diff
  code blocks in Markdown, which were mapped before their grammars were registered.
* **Open files follow changes made outside the editor.** A file edited in the terminal, written
  by a program or by the remote IDE kept its old text in the editor, and the next save (or auto
  save) silently put the old text back. When NativeForge comes back to the front, open files that
  changed on disk are read again; a file with unsaved edits keeps them and a message says the
  disk has another version.
* **Clean build** (command palette): deletes what earlier builds left in the build folder so the
  next build configures and compiles from scratch. Code intelligence's index stays. Make and Ninja
  projects keep the files their own scripts wrote beside the sources.
* **Duplicate a project** from its menu on the home screen. The copy gets the source files (what
  Save as .zip packs) under a new name and opens; build output and git history stay behind. A copy
  of a project that is not trusted yet asks before its first build too.
* **Copy path** in the explorer's long-press menu copies the path relative to the project.
* A build no longer ends with an error when a program or script prints a line such as
  `file:99999999999: error: ...` (the line number was read as a 32-bit number and threw).
* Packages from the Termux repository no longer reach into the Termux app's folder. Links in a
  package that pointed to `/data/data/com.termux/files/...` now point to the same file in
  NativeForge's own folder, at install and, for packages installed before, when the app starts.
  With the Termux app also installed, such links failed with "Permission denied"; this is the
  likely cause of pip failing to load its certificate bundle in the terminal.

## 0.16.0 — home screen widgets, git workflow, find references, 50 themes, new tool examples

* **Home screen widgets for projects.** A 1x1 widget builds what changed and runs a project with
  a tap, like the Run button, for projects in NativeForge and folders opened from the phone or an
  SD card. It shows the project's icon and colour, or an image picked in the project's new
  "Home screen widget…" menu, which can also place it on the home screen. Missing projects show
  "Not found"; untrusted projects and failed builds offer to open the IDE.
* **Export icon preview matches the app.** The Export screen showed a blue `<>` as the default
  icon while exported apps got a coloured `</>`. The default is now a plain, generic icon (four
  grey tiles on black), and the preview draws the exact foreground layer the export writes (the
  template's own one, or the chosen image as the export scales it), cropped like a round launcher.
  "Choose image" also works again: every picked image was refused as "not an image", and an
  existing `icon.png` was silently replaced by the default in exported apps.
* **50 themes.** 18 new app themes, each with its editor theme: Material, Material Ocean,
  Material Darker, Gruvbox Soft, GitHub High Contrast, Dracula Soft, Houston, Andromeda and
  LaserWave (dark); One Light, Light+, Catppuccin Latte, Rosé Pine Dawn, Gruvbox Light,
  Everforest Light, Vitesse Light, Night Owl Light and Material Lighter (light). There are now
  39 dark and 11 light themes, all checked for readable text and completion popups.
* New example **Bluetooth scanner (Halo)** (C++, raylib, NativeActivity): lists nearby BLE
  and Classic devices with smoothed RSSI, estimated distance, address type and vendor; a
  proximity radar; a page per device with the RSSI chart, advertising interval, PHYs, the
  advertisement field by field, decoded payloads (iBeacon, AltBeacon, Eddystone, Apple
  Continuity and Find My, Swift Pair, Fast Pair, Ruuvi, BTHome, trackers) and raw AD
  structures; GATT inspection that only reads; controller features and a CSV export. A demo
  mode simulates devices. Programs reach Android's scanner through the new host helper
  `BluetoothScanner` (feature/runner), and exports get a **Bluetooth** permission switch.
  The IDE now declares the Bluetooth and location permissions; location is only asked for
  when a program starts scanning.
* **Readable suggestions on every editor theme.** On nine dark themes (Dark+, GitHub Dark,
  Monokai, Solarized Dark, Vesper, Vitesse...) the highlighted suggestion was white text on a
  light grey row. The completion list, its highlighted row, the error tooltip and the text
  actions are now checked for contrast whenever a theme is applied and get colours made from
  the theme's own background and text when they would be hard to read; a list the theme gives
  no colour takes a shade of the editor background instead of a neutral grey.
* **Member suggestions after `.`, `->` and `::` more often.** They only opened when exactly one
  character was typed, so the symbol bar's `->` and `::` keys and keyboards that commit a word
  together with its dot never opened them. A setting turns them off (Settings > Code
  intelligence > Suggest members after . -> ::).
* **Suggestions button next to undo.** The toolbar's suggestions button (Ctrl+Space) moved from
  the end of the row, off screen on a phone, to right after undo/redo; a setting hides it. It
  shows a plain grey `{…}` like the other text buttons instead of a blue sparkle.
* **Project icon and color.** The new project screen has an "Icon and color" row that opens a
  dialog with a live preview, 32 icons (one shows the project's initials) and 13 colors; each
  project card's menu opens the same dialog later. The choice is saved in `nativeforge.json`
  (`appearance`); "auto", the default, keeps the icon and color picked from how the program runs.
* **Find references** (Shift+F12, toolbar, command palette): every place a function, variable or
  type is used, grouped by file with the line, like Search in project; a tap opens the file
  there. References in headers outside the project are counted. Setting: Find references.
* **Parameter hints**: after the `(` of a call or a `,` between its arguments, the function's
  signature shows above the editing toolbar with the current parameter in bold, the overload
  number and the first line of its documentation; it follows the caret and closes when the caret
  leaves the call (or on a tap). Ctrl+Shift+Space and a toolbar button show it any time.
  Setting: Parameter hints.
* **Five new developer tool examples** in New project, each split into several files:
  * **Crypto and encoding bench (Bitsmith)** (C, ncurses, terminal): hashes, HMAC, Base64/32,
    JWT with signature checks, TOTP codes, UUIDs, passwords, dates and number bases, every
    algorithm written from its standard, with 26 known-answer tests from the RFCs built in.
  * **SQLite workbench (Strata)** (C++, Dear ImGui + SQLite on SDL3): opens any `.db`
    read-only (writes need an explicit switch), browses tables and the schema, and runs SQL
    off the UI thread with query plans and CSV export.
  * **Disk space map (Spacemap)** (C, SDL3 + SDL3_ttf): scans storage on a thread without
    following links, shows it as a treemap with the largest files, file types and byte-for-byte
    duplicates, and deletes only after a two-second press.
  * **Sensor lab (Seismo)** (C++, raylib, NativeActivity): every sensor's specifications, an
    oscilloscope with CSV recording, FFT with the peak frequency, sampling jitter statistics,
    a bubble level and a tilt-compensated compass; sensors stop in the background.
  * **Network diagnostics (Tracer)** (C, LVGL): dig-style DNS with its own query builder and
    parser (EDNS, TCP fallback), ping with a round-trip chart and traceroute on unprivileged
    ICMP sockets, parallel TCP port checks, TLS certificate chains and HTTP headers through JNI,
    and whois with registry referrals.
* **Complete git workflow on the phone.** The Changes tab now shows the branch with how far
  it is ahead of or behind its remote, has Pull and Push buttons and a menu with Fetch,
  Branches, History, Stashes, Remotes, Tags, Undo last commit and Sign in. Branches can be
  created, switched (a remote branch becomes a local one that follows it), renamed, merged
  and deleted. History lists commits, what each changed (renames included) with diffs, and
  can revert a commit. Files can be staged and unstaged one by one, the commit takes only the
  staged ones, and the last commit can be amended. Remotes can be added (a repository made
  with Initialize can now be pushed), changed and removed, and the first push of a new branch
  makes it follow the remote. A merge, pull or revert that stops on conflicts shows a banner
  with Mark resolved and Abort; a real merge only starts with no uncommitted changes, so
  aborting it never loses work. Stashes keep new files too, tags can be created and pushed,
  and the explorer can add a file or folder to `.gitignore`. Sign-in is per server, kept
  while the app runs, and remembered (encrypted with an Android Keystore key) only when asked.
* **Choose the CMake program to run, and run CTest.** A CMake project that builds an
  application and its unit tests no longer runs whichever program was linked last: the build
  reads every target's real output file through CMake's File API (programs in subfolders or
  renamed with `OUTPUT_NAME` are found), and "Choose program to run…" in the menu picks the
  target that Build and run starts (`runTarget` in `nativeforge.json`, also in Build settings).
  "Run tests (CTest)" builds every target and runs `ctest --output-on-failure` in the terminal.
* **Download progress.** Installing the toolchain shows how many MB are downloaded and moves
  the bar while the archives download, instead of staying at 0% for minutes. The Packages
  screen shows the size downloaded of the archive being fetched.
* **Downloads cannot fill the storage.** A package archive that grows past the size its index
  announced is stopped and deleted, instead of being written until the checksum check at the
  end.
* **Remote access Stop then Start.** Starting remote access right after stopping it no longer
  leaves the service on "Starting…" with no server, holding its wake lock.
* **One way to build.** The Build button, clangd, the remote web IDE and the APK, AAB and
  web exports now go through the same steps (`core/usecases`), tested on their own, instead
  of four copies. The Home, Packages and Export screens get only the services they use.
* **Builds always end.** A compiler that cannot start (missing or not executable) fails its
  step with a line saying why instead of stopping the build with an error, and a toolchain
  that could not be prepared is reported in the log. The whole build, planning included, runs
  off the main thread.
* **Editing a script in the browser keeps it executable.** Saving from the remote web IDE kept
  replacing the file without its executable bit; it now keeps the file's permissions, like a
  save in the app. Generated files (compiler configs, wrappers, clangd's files) are written
  atomically and only when they change.
* **Safer package lists.** A package index larger than 64 MiB, downloaded or unpacked, is
  refused with a message instead of running the app out of memory, and the next mirror is
  tried.
* **Remote IDE fixes.** A finished build is no longer shown as still running, and a build that
  ends while it starts the program no longer marks a newer build as finished. Programs run in
  the browser's terminal with the same environment as in the app's terminal, and clangd's
  threads follow the device's memory there too.
* **Exports only package a successful build.** A failed build that still left an earlier
  program behind is reported as failed instead of exporting that old program.
* **Signing keys are not lost to a damaged index.** If the list of saved keys is damaged, it
  is kept aside as `keystores.json.corrupt-<time>` instead of being overwritten by the next
  key. If it cannot be read at all, it stays in place and no key can be added until a restart.
* **Reanalyze project.** A new item in the workspace menu (and the command palette) restarts
  clangd with the installed libraries and the current flags, parses every open file again and
  rebuilds the project index, so headers of the project stop reporting a library as missing
  after it was installed. The same happens on its own when libraries are installed; when a
  build installs them, clangd waits until the build ends and reads the compilation database it
  left (CMake's own one). A clangd that is shutting down can no longer bring back its stale
  diagnostics.
* **Smoother typing and project opening.** Completion asks clangd after a 150 ms pause in
  typing instead of on every letter, and clangd, project summaries and git status run below
  the UI's CPU priority. An auto save no longer re-reads the file tree and the git status. Typing
  recomposes only the caret position and undo buttons, not the whole workspace. Opening a
  project shows the first file before clangd starts and no longer lists folders on the main
  thread, and New project checks names in a device folder in the background.
* **Removing a package asks first.** Remove on the Packages screen opens a confirmation
  dialog, so a stray tap no longer deletes an installed library or tool.
* **Projects unpacked from a zip made in another time zone build again.** A zip stores local
  times without a zone, so its files could land hours in the future, and CMake + Ninja stopped
  with "manifest 'build.ninja' still dirty after 100 tries" (Make rebuilt everything every time).
  Builds now set project files dated in the future to the current time first and say so in the
  log.
* New bundled library: **flecs 4.2.0** (`flecs`, static), the entity-component-system with
  queries, systems, pipelines, prefabs and relationships, from C and C++17. Built from the
  release's single-file source like the other libraries; desktop builds of generated CMake files
  find it with `find_package(flecs CONFIG)`.
* New example **Expert file manager (Inode)** (C++20, SDL3 + SDL3_image + SDL3_ttf): a
  two-pane file manager in black with an amber accent. Multi-select, copy and move with
  conflict choices (overwrite, skip, keep both), rename, delete, new file or folder,
  properties (permissions, owner, inode, totals), sorting, hidden files and go to folder.
  Browses zip, APK/JAR (with the APK Signing Block listed), tar, tar.gz and gz like folders
  and extracts them with its own DEFLATE decoder (no zlib), refusing `..` paths and links.
  Image viewer with pinch zoom and swipe, text and hex viewers, and Open with / Share, which
  use the new host helper `io.nativeforge.feature.runner.FileOpener` and its FileProvider.
  Copies, moves, deletes and extractions run on a worker thread with progress and Cancel.
* **TagShell** reads contactless bank cards (EMV): the payment applications (PPSE, or the
  well-known AIDs on older cards), card number (masked until asked), expiry and start dates,
  cardholder name, issuer country, PIN tries left, the card's transaction counter and, when the
  card keeps one, its log of recent purchases (date, amount, currency, merchant). Only public
  data: no PIN, CVV or keys. Also fixes a crash on the first real tag (a JNI array used after
  it was deleted).
* New example **Network scanner (NetSpecter)** (C++, raylib, NativeActivity): maps the devices
  on the Wi-Fi network (ICMP and TCP sweeps, ARP table, NetBIOS, mDNS, SSDP/UPnP, reverse DNS,
  an IEEE OUI vendor table) and guesses each one's type, model and OS from the evidence, with
  the reasons shown. Six tabs: SCAN (radar and device list), NET (link, Wi-Fi, subnet, gateway,
  DNS, public IP), SPEED (Cloudflare download/upload with parallel streams, ping, jitter,
  bufferbloat grade), PORTS (top ports, 1-1024 or all 65535, with service banners), NERD
  (traffic and scan statistics) and LOG. Android APIs through JNI (WifiManager,
  ConnectivityManager, TrafficStats, HttpURLConnection). Hacker look: CRT shader with
  scanlines, glow and glitches, digital rain, and synthesized sound effects.

* **Exported graphical apps have one entry in the recent apps.** Opening an exported NativeActivity,
  SDL3 or SDL2 app no longer leaves a second, empty "app" next to the program in the recent
  apps: the program now replaces the launcher in the app's own task, and tapping the app icon
  while it runs brings it back instead of restarting it. The IDE keeps running programs in their
  own task next to it.
* **Security and stability audit.** Git no longer runs `filter` commands from a project's own
  `.git/config` (they ran on status, commit and discard, so a folder from shared storage could
  run code just by being listed), and pull never fetches submodules. A failed save (full disk,
  removed SD card) shows a message and keeps the tab instead of closing the app; two saves of
  one file no longer race. Project keys cannot leave the workspace, a linked `assets` folder is
  not exported, and the untrusted-projects list is written atomically. The remote server starts
  at most one build at a time, closes a signed-out browser's terminals on the next keystroke,
  never leaves a clangd running after it stops, and frees its port when it fails to start. A
  hanging clang-format times out, a failed download leaves no partial file, a cancelled clone
  (leaving the screen) cleans up, and the console survives display size, font size and language
  changes.
* **Second audit: lost edits, stuck states and torn files.** Renaming a file open in the split
  editor, a git pull or discard, and a delete that failed half way no longer throw away unsaved
  edits; rename symbol edits background tabs in memory instead of overwriting them from disk.
  Go to definition, search results and build errors move the caret once the file is really open.
  A build or git operation that fails unexpectedly no longer leaves the Build button or the
  Changes panel locked, a second tap no longer starts a second export or git operation, and a
  quick double back no longer leaves a blank screen. Incremental builds rebuild after a failed
  step with new flags; CMake without a target and a program path that names a folder are
  reported instead of "run". Project settings, linked paths, the installed-packages list (now
  shared safely with the `pkg` command), the signing key index and remote saves are written
  atomically and synced; a failed export keeps the previous APK and a failed reinstall no longer
  counts as installed. Large icons are decoded at a reduced size, a cut-short runtime template
  copy no longer breaks every later export, a runaway search regex stops when cancelled, and
  Stop during remote access start-up really stops the server. Git never creates real links,
  even in a repository another tool set up with `core.symlinks=true`.

## 0.15.3 — library updates, new examples, tablets, export code as .zip

* New **NFC toolkit (TagShell)** example in C (SDL3 + JNI + stb_image), split into seven files:
  a hacker-style NFC tool with animations (hex rain, scanlines, glitches, radar, scrambled
  reveals) and sound effects synthesized on the fly. READ shows tag type, technologies, serial,
  ATQA/SAK, the NXP originality signature checked with ECDSA on secp128r1, password protection,
  memory, NDEF size and every record (open, details with hex, copy). WRITE builds text, URL,
  phone, e-mail, SMS, location, Wi-Fi, contact, app, custom MIME, Bluetooth and image records
  (pixel editor or imported picture, dithered into a tiny indexed PNG) and writes them, with
  batch mode and optional lock after writing. MEM is a colour-coded memory map with page
  editing; TASKS has copy, erase, format, lock read-only, set/remove password (NTAG21x,
  Ultralight EV1), unlock + read and raw hex commands; LOG traces every command. Irreversible
  actions need a button held for 3 s. A virtual NTAG215 (saved to a file) lets phones without
  NFC, the emulator and the desktop try every feature.

* The **NFC tag reader** example is now a low-level dump in a green-on-black terminal (C and
  C++). Besides UID, technologies and ATQA/SAK, it decodes the SAK and ATQA bits with a chip
  guess, the UID maker (ISO/IEC 7816-6), NFC-B frame limits, FeliCa PMm and system code, and
  the NDEF message byte by byte (hex dump, record header flags, TNF, URI prefix codes, smart
  posters, Wi-Fi and Bluetooth pairing records). It then talks to the tag with `transceive()`
  and shows the trace: GET_VERSION, READ_SIG and a page dump with CC and AUTH0 decoded on
  Ultralight/NTAG, a MIFARE Classic sector dump with the public default keys and access bits,
  ISO 15693 system info and blocks, and APDUs on smart cards (DESFire GetVersion, SELECT PPSE
  as a BER-TLV tree, the Type 4 CC file). Read-only; reading runs on its own thread, repeated
  hex rows collapse to `*`, and A-/A+ and COPY (to the clipboard) buttons were added.

* Every bundled library updated to its latest release: SDL 3.4.22 (and its Java glue),
  SDL_image 3.4.10, SDL_mixer 3.2.6, SFML 3.1.0, Allegro 5.2.11.3, Box2D 3.2.0, Lua 5.5.1,
  Dear ImGui 1.93.1, SQLite 3.55.0, ncurses 6.6 (20260608), FreeType 2.15.0, libogg 1.3.6,
  FLAC 1.5.0, libjpeg-turbo 3.2.1, raygui 5.0, GLM 1.0.3, nlohmann/json 3.12.0, EnTT 4.0.0,
  miniaudio 0.11.26 and stb (Nov 2026, with its security fixes). SDL 2.32.10, its satellites,
  raylib 6.2, LVGL 9.6, Slint 1.19.1, Box3D 0.1, libvorbis 1.3.7 and libpng 1.6.59 were
  already the latest.
* Box2D 3 replaces the 2.4 C++ classes with a C API (`b2CreateWorld`, `b2BodyId`...); the
  2D physics example is ported. EnTT 4 needs C++20, so the particles example now asks for it.
  Projects that use Box2D 2.4 code need porting (see Box2D's migration guide).
* SFML 3.1 links Mbed TLS 3.6.8 and libssh2 1.11.1 (TLS and SFTP in its network module) and
  HarfBuzz 15.2.0 and SheenBidi 3.1.0 (text shaping), built from pinned sources like the rest.
  It needs CMake 3.28, so `packages/build-android-libs.sh` now uses the SDK's CMake 3.31.6.
* Allegro 5.2.11 rewrote its SDL joystick driver but still crashes when SDL reports the
  accelerometer as a joystick and `al_install_joystick()` was not called (it now reads through
  a NULL joystick). The `fetch_allegro` patch is redone for the new driver.
* Two new SDL3 examples, in C and C++, for files outside the app: **Save text to Documents**
  (type a note and save it with `fopen()`/`std::ofstream` as a `.txt` in
  `Documents/<project>`, or add it to a journal; the saved files are listed and open back
  into the editor) and **Mini file explorer** (shortcuts to Download, Documents, DCIM and the
  app's private folder, folders first with sizes and dates, Back history, hidden files,
  text or hex preview, New folder, Delete with a confirmation). Both ask for the storage
  permission with `SDL_RequestAndroidPermission` where Android needs it, and the explorer
  opens the All files access setting in exported apps on Android 11+.
* Export permissions: new **Shared storage** (READ/WRITE_EXTERNAL_STORAGE) and **All files
  access** (MANAGE_EXTERNAL_STORAGE) switches. Exported apps no longer ask at start for
  storage permissions that their Android version ignores, and set
  `requestLegacyExternalStorage` so file paths in shared storage work on Android 10.
* Allegro programs no longer show a black window that closes at once on phones. SDL2 on
  Android reports the accelerometer as a joystick, and Allegro's SDL backend handed its events
  to the joystick event source even when the program never called `al_install_joystick()`:
  it locked a NULL source and crashed (SIGSEGV) in the first `al_wait_for_event()`.
  `fetch_allegro` now patches `src/sdl/sdl_joystick.c` to drop joystick events while the
  joystick is not installed and to find joysticks by SDL instance id instead of using it as an
  array index. Installed projects pick up the rebuilt `allegro` package at their next build.
* When a graphical program crashes, the build output now says so with the signal and a
  backtrace (the `:runner` hosts install the native crash recorder with the run's error file).
  Programs' stdout and stderr go to the log under the tag `Program`, so `printf` output shows
  up in More › Program log instead of being lost.

* Each project's ⋮ menu in the home list has **Save code as .zip…** (system save dialog) and
  **Share code…** (share sheet). `core/project` `SourceArchive` packs everything under one
  `<project>/` folder and leaves out build output (`build/` and `out/` at the root, `.git`,
  `.cache`, `.nativeforge`, `CMakeFiles` and similar at any depth, compiled ELF and `ar` files
  found by magic bytes) and symbolic links.
* Tablets: Home shows projects in a grid, Export has two columns from 840dp, and Packages,
  Settings and Remote access keep a readable width (`core/ui` `Adaptive.kt`). The console's
  extra keys share the whole width when they fit and the terminal font defaults to 14sp on
  tablets. The raylib, SDL3 and LVGL examples count the screen's short side as at most 480dp,
  so controls keep a phone-like size and the extra room shows more of the game.
* The terminal no longer prints `bash.bashrc: Permission denied` on phones that also have
  Termux: `TermuxShellPatch` rewrites bash's compiled-in `SYS_BASHRC` to a path that never
  exists, and `ShellSetup.prepare()` patches bash when the terminal opens.
* Security and stability audit (second round, see `docs/SECURITY.md`): uninstalling a package
  no longer follows folder links (it could delete other packages' files); the 3D viewer checks
  indices, counts and external buffers of glTF/PLY/TGA files before allocating or uploading;
  process output lines are capped at 16 KB; stopping a build sends SIGTERM first (make and ninja
  stop their compilers), then SIGKILL after 2 s; source zips sanitize `\` and control characters in names; an unreadable launch
  intent no longer closes the IDE; export refuses version names and app names with path
  characters or line breaks; project walks no longer enter folder links.

## 0.15.2 — export fixes for package libraries

* Exported programs that use bundled libraries no longer stop with `library "….so" not found`
  (the ncurses example needed `libformw.so.6`). `clang.cfg` puts the toolchain's `-L` before
  every command line flag, so `-l<name>` found Termux's shared copy, which runs in the IDE
  through the rpath but is not in the APK. `core/build` `PackageLibraries` now links each
  package library by the path of its file in the package (`lib<name>.so` with a soname, else
  `lib<name>.a`) in the built-in build, CMake (`CMAKE_*_STANDARD_LIBRARIES`,
  `NATIVEFORGE_LIBRARIES`), Make (`LDLIBS`) and the `cc` wrapper, which also swaps a
  Makefile's own `-l<name>`. `-lz` links Android's `libz.so` instead of Termux's `libz.so.1`.
* Export installs the project's missing packages before building, as the editor's build does,
  instead of silently using Termux's headers and libraries.
* The exporter refuses a program whose `DT_NEEDED` entries nothing in the app or Android
  provides, with a message naming the library, instead of an APK that cannot start.
  `ElfDynamicInfo` and the Android system library list move to `core/toolchain`.
* Tests: `BundledLibrariesTest` checks every bundled archive for every ABI (link names exist
  or are system libraries, shared libraries have their file name as soname, and their
  `DT_NEEDED` entries are bundled or part of Android); the emulator smoke test links an
  ncurses + zlib program with the real Termux clang and fails if it needs anything else.

## 0.15.1 — Allegro, NFC example, terminal tabs, one APK per architecture

* Terminal sessions: the terminal button opens shells in tabs. Add one with +, tap a tab to
  switch, long-press it to rename or close it, and the ⋮ menu lists every session with its
  state and folder. Leaving the terminal keeps the shells running; opening it again brings them
  back. Running a project still opens its own console, as before.
* New bundled library `allegro`: [Allegro](https://liballeg.org) 5.2.10 with the primitives,
  image (BMP, PCX, TGA, DDS, PNG, JPEG), font, TTF, audio, acodec (WAV, Ogg Vorbis, FLAC, MP3),
  color, memfile and main add-ons, as one shared library each. Allegro's own Android port needs
  its Java activity, so NativeForge builds Allegro's SDL2 backend and programs run in the SDL2
  host; `allegro5/allegro.h` renames `main(int argc, char **argv)` to `SDL_main` there, so
  desktop Allegro code builds unchanged. `find_package(Allegro)` and the `allegro*-5`
  pkg-config files also work.
* New "Allegro game" template in C and C++: bouncing balls with a 60 Hz timer, an event queue
  for taps, clicks and keys, shapes from the primitives add-on and text from the TTF add-on
  (Android's Roboto). Its CMakeLists.txt and Makefile find Allegro with pkg-config on desktop
  systems.
* New "NFC tag reader" example in C and C++ (SDL3 + JNI): hold a tag, card or sticker to the
  phone to see its ID, technologies, NfcA ATQA/SAK, MIFARE Classic size, ISO-DEP historical
  bytes and NDEF records (text, links, MIME and external records), read with `android.nfc`
  classes through JNI. Shows when the phone has no NFC, NFC is off (with a button to the NFC
  settings) or an exported app lacks the permission. Android hands tags to a Java callback, so
  `feature/runner` adds `io.nativeforge.feature.runner.NfcReader` (`start`, `status`, `poll`,
  `stop`, `openSettings`), usable from any host (NativeActivity, SDL3, SDL2) by name through
  the activity's class loader.
* The IDE declares `android.permission.NFC` (normal permission; NFC stays optional) so
  programs run from it can read tags. The export screen has an "NFC" permission switch, and
  templates can preset export permissions (the NFC example turns it on).
* One IDE APK per architecture instead of one for all: `arm64-v8a` (nearly every current
  phone) and `armeabi-v7a` (older 32-bit phones), each with only its own native libraries and
  bundled packages, so the download is about half as large. `app` has product flavors `arm64`,
  `arm` and `x86_64` (emulator only, for CI); the app reads its ABI from `BuildConfig.ABI`.
  CI and releases build arm64-v8a first, then armeabi-v7a, and publish each as soon as it is
  signed. Both APKs share one `versionCode`, so either one updates 0.15.0 in place.
* Internal: `WorkspaceViewModel` delegates to one part per feature (files, Git, search, code
  intelligence, `nativeforge.json`, build), and the larger template sources moved from
  `TemplateSources.kt` to resource files.

## 0.15.0 — performance overlay, new project screen

* Performance overlay, per project (Build settings › Run as › Performance overlay, saved as
  `performanceOverlay` in `nativeforge.json`), for runs from the IDE only. Over graphical
  programs (NativeActivity, SDL3, SDL2): FPS, average and worst frame time, slow frames, a
  graph of the last 120 frames, time blocked in the swap (GPU or vsync wait), CPU (share of
  a core, core clocks), RAM and its peak, malloc heap, graphics memory, threads and the
  busiest ones, and battery temperature, power and thermal status. GPU load and clock show
  where the kernel lets apps read them (often not on recent phones). A tap collapses the
  panel to one line, a drag moves it; both are kept for the next run. Console programs get a
  bar above the terminal (CPU, RAM, threads, time; tap for details) that keeps the final CPU
  time and peak RAM when the program exits. Frames are counted by PLT-hooking the program's
  own present calls (`eglSwapBuffers`, `SDL_GL_SwapWindow`, `SDL_RenderPresent`,
  `vkQueuePresentKHR`); nothing is hooked or sampled while the overlay is off, and sampling
  stops while the program is in the background.
* New project is a full screen in the Export style: name and location, a template gallery
  with category filter and search, template details, language, build and display options,
  and a summary bar with Create. Two panes on wide screens. The name defaults to a free one
  from the template.
* `nativeforge.json` is read again before every build and run, when it is saved from the
  editor, and around the Libraries, Build settings and Export screens, so hand edits apply
  without reopening the project and are no longer overwritten.
* Code completion asks clangd only while a word is typed, after `.`, `->` or `::`, or in an
  `#include`; Enter makes a new line unless a suggestion is highlighted. Settings › Code
  intelligence › "Enter accepts suggestion" restores accepting with Enter.
* Security: remote access refuses mobile data interfaces and limits request sizes,
  connections and slow requests; projects that were cloned, copied or opened from outside
  ask before their first build.
* New app icon (braces around a hammer) and a symmetric README screenshot layout.

## 0.14.0 — Slint

* New bundled library `slint`: [Slint](https://slint.dev) 1.19.1, a declarative UI toolkit
  (screens described in `.slint` files, logic in C++). The package holds `libslint_cpp.so`
  with Slint's software renderer, its C++ headers, and `slint-compiler` built for Android.
  Slint's own Android backend needs Skia, so programs use `slint_nativeforge.h` instead: a
  Slint platform on the SDL3 host that copies the rendered pixels to the window (only the
  parts that changed), turns taps, keys and text into Slint events, follows rotation, screen
  density and the system bars, and shows the keyboard on request. Built from Slint's release
  tag with Rust by `packages/build-android-libs.sh`; see `packages/README.md` for the
  license choice (GPL-3.0-only as redistributed; programs may use Slint's Royalty-free
  License).
* Packages can ship code generators (`generators` in the index). The built-in build runs
  them before compiling, so every `.slint` file becomes a header (`app.slint` → `app.h`)
  in `build/<type>/generated/`, which is on the include path. The step is skipped while
  the header is newer than the `.slint` file and its imports (the compiler's depfile), and
  C++ files that include a regenerated header are rebuilt. CMake projects use Slint's
  `find_package(Slint)` and `slint_target_sources()`, with the same on-device compiler.
* Errors and warnings of the Slint compiler (and other tools with Rust-style
  `error:` / `-->` messages) show up in Problems with their file and line.
* New templates: "Slint app" (a text field with the keyboard, buttons, a slider and a dark
  mode switch from Slint's Material widgets, with a C++ callback) and the "Phone dashboard
  (Slint)" example: a black, monochrome dashboard with a battery ring (level, temperature,
  voltage, current, health), CPU usage with a one-minute graph and a bar per core, RAM and
  swap, storage, Android's thermal status and headroom, the temperature sensors and the
  screen. Data comes from JNI (`ACTION_BATTERY_CHANGED`, `BatteryManager`,
  `PowerManager`), system properties, `statvfs()` and Linux files, read on a background
  thread once a second and passed to the UI with `slint::invoke_from_event_loop()`.

## 0.13.0 — projects that build on desktop too

* CMake and Make templates write build files with two branches. Inside NativeForge
  (`NATIVEFORGE` set by the build) nothing changes: graphical runtimes build a shared
  library and libraries come from More › Libraries. Elsewhere a desktop branch builds an
  executable and finds the same libraries with `find_package()` (CMake) or `pkg-config`
  (Make), as installed by apt, dnf, pacman, Homebrew, MSYS2 or vcpkg, so a project builds
  on Linux, macOS and Windows without changes. The library mapping lives in
  `DesktopLibraries`. Templates using `android_native_app_glue` still build with the NDK's
  toolchain file and stop with a clear message on desktop; LVGL examples say they have no
  desktop build yet. The Makefile lists sources with a pure Make wildcard instead of
  `find(1)`, which differs on Windows.
* CI: Robolectric's Android jar is resolved by Gradle from Google's Maven mirror, so app
  tests no longer fail when Maven Central rate-limits the runner.
* Web export of ncurses programs: the "Text UI (ncurses)" example failed to link for
  WebAssembly (the bundled ncurses is an Android library) and the export screen showed
  only clang's last line. Web builds now compile NativeForge's own curses for WASI with
  the program (windows, colors, line drawing, keys, mouse, panels, wide characters), and
  the page's terminal switches to a full screen for it: cursor addressing, keys sent at
  once, a key bar for phones, taps as clicks and rotation as `KEY_RESIZE`. A failed web
  build lists every error, with undefined symbols summed up and a hint about libraries
  that exist only for Android.
* Web page terminal: box-drawing and block characters are drawn by the page (CSS lines
  on fixed-width cells) instead of the font, so borders join up on phones whose fonts
  have no such glyphs or give them another width. Text with the same colors shares one
  span, which also removes seams between cells.
* The in-app preview of a web export loads the page from a fixed https address answered
  by the app itself (a real origin, nothing reaches the network) instead of a data URL,
  shows script errors under the page, and says when the phone's WebView is too old for
  JavaScript Promise Integration.
* Export screen: one screen for both targets. Two cards at the top choose "Android app"
  (APK or AAB) or "Web page" (WebAssembly); each shows only its own settings, and the
  progress, result and build button stay at the bottom. The workspace menu entry is now
  "Export (Android, Web)".
* Home screen: "New project" is a large filled button at the top, with Open folder and
  Clone beside it, and stays at hand as a floating button once the list scrolls. Longer
  lists get a search field (name, language, build system, libraries). The empty screen
  explains what NativeForge does.
* Messages ("Copied", "Project deleted") follow the app theme: snackbars were white in
  dark themes, and the build panel's copy button used a system toast.
* New examples calling Android's own APIs: "Android APIs (terminal)" (C or C++: system
  properties, CPU and memory, the sensor list and live readings with ASensorManager, the
  Android log) and "Android APIs (raylib)" (C++: sensors to roll a ball, AConfiguration,
  and JNI for android.os.Build, the battery broadcast, Display rotation and Intents that
  open a web page or share text).
* Fixed: console programs that use Android's libraries (libandroid, as in the terminal
  example) stopped at start with `cannot locate symbol "Xzs_Construct"`: the toolchain's
  `LD_LIBRARY_PATH` gave system libraries Termux's `liblzma.so`, which has the same name
  but another API. Console runs now preload the system's copy (`ProgramEnvironment`),
  unless the program links liblzma itself. The home screen's "New project" button uses
  the same neutral style as the other tiles.

## 0.12.1 — libraries recognized at once, editor fixes

* Fixed: in a project whose libraries were not installed yet, clangd reported their
  headers and functions as missing, and kept doing so after the libraries were installed
  (by a build, the Libraries dialog or the Packages screen) until the project was
  reopened: clangd had been started with the include folders of the installed packages
  only. The package manager's installed list now changes once at the end of every
  install, update or uninstall (also one that failed half-way, for the packages it did
  install), and the workspace follows it: when the libraries the project uses differ from
  the ones clangd runs with, clangd restarts with them and the open files are checked
  again. No polling, and installing unrelated packages restarts nothing. With the
  workspace in the background (Packages or Settings on top) clangd only starts again when
  the workspace is back, and with the new libraries (it used to restart with the old ones).
* Fixed: the error tooltip shown when tapping a diagnostic (an undeclared variable, for
  example) stayed on screen for a few seconds after leaving the project. It is a separate
  window, which sora-editor only closed when the editor view was released at the end of
  the exit animation; the workspace now closes the editor's popups as soon as it is left
  or paused.
* Fixed: a crash on start-up when the toolchain check returned at once (a field used
  before it was initialized in the home screen's view model).
* Editor font size: only a real pinch saves a new size, and Settings − / + step from the
  saved value, so fast taps cannot write a stale size. "Editor font size" and "Terminal
  font size" have distinct labels.

## 0.12.0 — remote access, faster editor, voxel sandbox

This release also announces the work listed under the next two headings, which was
already in the code of 0.11.1 but not in its changelog.

* Fixed: with a project open, the font size in Settings and the size on screen could
  disagree, and changing it in Settings sometimes seemed to do nothing. Pinching the
  editor (sora-editor zooms on its own) or the terminal changed the size on screen
  without saving it: Settings still showed the old number, and the next screen change
  (back from Settings, a split editor, a preference toggle) jumped back to it. A pinch now
  ends on a whole size inside the Settings range (editor 10–24 sp, terminal 8–24 sp),
  which is saved, so Settings, both editors and the next terminal show the same number.
  Keyboard zoom (Ctrl+=, Ctrl+-, Ctrl+wheel) goes through the same rounding, and the
  editor no longer lays the text out again when another preference changes. The
  terminal's pinch steps by one sp instead of 10 % of the pixel size, which drifted when
  rounding. The other settings were checked and apply at once in an open project.
* ncurses 6.6 bundled (`ncursesw`, with panel, menu and form; xterm-256color, xterm,
  vt100, linux and dumb compiled in, so TUIs run the same in the IDE terminal and in
  exported apps). New console templates, in C and C++: Text UI (ncurses), Multi-file
  program and Unit tests.
* LVGL programs draw at the screen's resolution instead of being scaled up 2–3x, so text
  is sharp (`LV_NATIVEFORGE_SCALE_PIXELS`, `lv_nativeforge_font(dp)`).
* Home: new, open and clone are one row of labeled buttons above the recent projects.
* Fixed: the collapsed editor theme row in Settings kept the previous theme's colors
  after an app theme change.
* Browser IDE: settings dialog (Ctrl+,) and right-click menus in the editor, tabs,
  explorer, terminals and output.

### Faster builds, a lighter IDE

* Faster highlighting in big files: colors appear for the screen right away instead of
  after the whole file was analyzed (sora-editor's TextMate analyzer tokenizes every line
  before it shows any color: about 4 s for stb_image.h with the C++ grammar on a desktop,
  much more on a phone). The exact pass now runs from the top in small steps, a screen far
  below it is colored at once from a guess that is corrected later, and an edit stops
  re-tokenizing as soon as a line ends as before. Files over 1 MB or 20 000 lines are
  colored only around the screen (no word completion or block lines), files over 8 MB are
  plain text, lines over 10 000 characters are not tokenized, and files up to 16 MB (was
  4 MB) open in the editor.
* "Voxel sandbox" example (raylib + Box3D): a first-person block world without end, made
  from noise as you walk (seas, beaches, forests, snowy peaks), in 16 x 16 chunks that are
  made, meshed and dropped a few per frame. Block-game movement: a box that collides with
  the blocks one axis at a time, with gravity, jumping, running, sneaking (which never
  steps off an edge), swimming and flying (double tap jump). Break blocks (hold a finger
  still), place them (tap), or punch things with the bare hand; a creative inventory holds
  25 blocks with textures drawn by code and ten Box3D things (balls, crates, barrels,
  beach balls, planks, bombs that blow craters, dominoes that stand where you tap, steel
  balls, cones, tyres). Only the chunks around the player get Box3D colliders; things
  farther away wait until it comes back. Drawing has ambient occlusion, see-through water
  and glass, and distance fog; keyboard and mouse work too (remote access). The source is
  split into a few files (`game.hpp`, `world.cpp`, `player.cpp`, `things.cpp`, `ui.cpp`,
  `main.cpp`). Screenshot in `docs/screenshots/voxel-sandbox.png`.
* CI: the NativeActivity examples (raylib, 2D/3D physics, voxel sandbox, paint, particles)
  are compiled and linked with the NDK against the bundled libraries, for arm64, armv7 and
  x86_64, as debug builds like the IDE's default (`.github/scripts/compile-examples.py`),
  so an example that stops building fails the pull request.
* Fixed: debug builds of the voxel sandbox did not link ("undefined symbol:
  b3InternalAssert"). Box3D's headers check `b3MakeQuatFromAxisAngle`'s axis unless NDEBUG
  is defined, and that check calls a function the bundled release build of Box3D leaves
  out; the example now builds its rotation itself.
* Fixed: tapping Install for the toolchain, or building a new project with libraries,
  could look as if nothing happened. Every install waits for the one before it, and the
  update of bundled libraries that runs at start-up (LVGL changed in this version) first
  downloaded Termux's package list, even though bundled libraries need nothing from the
  network. Bundled libraries are now planned from the APK's index alone; the toolchain
  banner and the build log say when an install waits for another one or reads the package
  lists; the Termux source falls back to Termux's primary server (packages.termux.dev)
  when the Cloudflare address does not answer or serves a broken index.
* CI: the release APK is checked for every bundled archive and its SHA-256, and an
  emulator job installs bundled libraries and the Termux toolchain with the APK's own
  `pkg` code (after R8), then builds and runs a C program with that clang.
* Fixed: the app could close a few seconds after leaving a project (for example the
  Box3D + Raylib example). Closing the project stops clangd; when clangd took more than a
  second to exit (still building a big file) it was killed, which closes its stderr pipe
  under the thread reading it, and that thread's "Stream closed" exception ended the app.
  Threads reading or writing process pipes (clangd, clang-format) and the file watcher
  now end quietly (`BackgroundThreads`).
* Crash reports kept on the phone: Kotlin/Java exceptions (uncaught exception handler),
  native crashes (a small signal handler, `libnativeforge_crash.so`, that writes the
  signal and backtrace and then passes the signal on to Android) and, on Android 11+,
  Android's own exit records (native crash tombstones on 12+, "not responding" traces,
  kills for low memory while on screen). After a crash the next start shows the report
  with Share and Copy; all reports are in Settings › Crash reports. Nothing is sent.
* CMake: NativeForge's own variables (compilers, flags, `NATIVEFORGE_*`) go in an
  initial-cache script (`-C build/<type>/nativeforge-init.cmake`) instead of `-D` options,
  so CMake no longer warns about the ones a project ignores, without the deprecated
  `--no-warn-unused-cli` (CMake 4.2 prints a warning for it; `-Wno-unused-cli` is ignored
  by CMake 3.x). The project's own CMake options stay `-D` and win. New CMake templates
  use `cmake_minimum_required(VERSION 3.22...4.2)`.
* Syntax highlighting for the other files of a C/C++ project, in the app's editor and in
  the browser IDE: JSON, YAML (also `.clang-format`, `.clangd`, `.clang-tidy`), TOML,
  INI/`.editorconfig`, Makefiles, shell, Python, Markdown, XML, GLSL shaders and diffs
  (CMake already had it). Toggle comment uses each language's comment (`#`, `//`).

* Built-in build: ccache in front of clang when the `ccache` package is installed (now
  part of the toolchain install; `pkg install ccache` for existing installs), also for
  CMake (`CMAKE_<LANG>_COMPILER_LAUNCHER`) and Makefiles (the gcc/cc wrappers). Build
  settings › Compiler cache turns it off per project.
* Precompiled header for the built-in build (Build settings › Precompiled header, or
  `precompiledHeader` in nativeforge.json): compiled once per language and loaded with
  `-include-pch`; clangd gets the same header with `-include`.
* Debug builds keep DWARF in `.dwo` files (`-gsplit-dwarf`), so links read less; links use
  lld explicitly (`-fuse-ld=lld`). Release builds (and so release exports) add
  `-ffunction-sections -fdata-sections`, link with `--gc-sections` and strip the symbol
  table (`-s`); the built-in build also uses ThinLTO with a cache. `-fvisibility=hidden`
  is not used: it would hide entry points hosts look up by name.
* Parallel jobs follow the free memory as well as the cores (512 MB per job).
* clangd: threads and the background index sized by cores and free memory, background
  index at low priority, and clangd stops 30 s after the app leaves the screen (it starts
  again on return). Editor changes reach clangd without copying the file on every key.
* Auto save writes 1.5 s after the last key (without formatting); every save is atomic
  (temporary file and rename). The explorer reads folders only when they open and
  refreshes on its own when files appear or disappear (inotify); "Go to file" still
  lists the whole project.
* Image previews stay in a memory-bounded cache that Android can empty
  (`onTrimMemory`). The terminal's start-up files are written in the background when the
  app starts, and `etc` is scanned for old Termux paths only once.
* Release APK shrunk with R8 (IDE classes and reflective libraries kept whole,
  no obfuscation): about 48 MB → 37 MB. A Baseline Profile for start-up, the workspace
  and the editor is installed by androidx.profileinstaller, also outside Google Play.
  Graphical programs start faster: their `:runner` process no longer builds the IDE's
  services.
* Compose treats `java.io.File` and read-only collections as stable
  (`compose-stability.conf`).
* Benchmarks workflow (on main and on demand): build planning time for a 600-file
  project, APK and dex size, and cold start on an emulator.

### Remote access: the IDE in a computer's browser

* Home › cast icon › Start: the phone serves the IDE over HTTPS to a browser
  on the same network (`core/remote`). Projects (create, open, delete),
  explorer (new, rename, move by drag and drop, delete, upload, download),
  editor tabs with CodeMirror 6 and clangd (completion, live errors, hover,
  F12/Ctrl+click definition, Shift+Alt+F format), quick open (Ctrl+P), build
  and run with output and problems, the built program as a download, and
  terminals on the app's bash that survive reconnects.
* Same look as the app: palette and editor theme come from the app's
  settings and follow changes live.
* Keeps working with the screen off (foreground service, wake and Wi-Fi
  locks, battery optimization exemption on request); stops after an idle
  time (30 minutes by default) or from the notification.
* Security: local networks and VPNs only, TLS with a device certificate whose
  fingerprint the app shows, one-time pairing codes, hashed session tokens,
  strict CSP, origin and host checks, project-confined file access
  (docs/SECURITY.md).
* Graphical programs (raylib, SFML, OpenGL ES, Vulkan, SDL2, SDL3, Dear
  ImGui, LVGL) show in the browser: the phone draws them on an off-screen
  display, encodes it as H.264 in hardware and the page decodes it with
  WebCodecs. Keyboard, mouse (buttons, wheel), touch and multi-touch go back
  to the program; a toggle sends the mouse as touch; full screen captures
  keys like Esc. The run button's menu still offers the phone's screen.
* Black screen while remote access is on (default on): pure black full
  screen for OLED phones that keeps the phone awake and unlocked, so the
  browser can start graphical programs; a tap shows the address, pairing code
  and buttons for 10 seconds.
* The program's picture follows the browser panel's size (also in full
  screen); a window size set in the code (raylib's InitWindow,
  SDL_CreateWindow without SDL_WINDOW_RESIZABLE) is kept and letterboxed.
  Fixed: moving the mouse over a raylib program without a button pressed
  counted as a touch.
* Drop files and whole folders from the computer on a folder in the
  explorer to upload them there (asks before replacing files).
* Fixed: every run of a graphical program (on the phone or in the browser)
  left its own entry in the phone's recent apps. Runs now share one task that
  leaves the recent apps when the program ends; streamed runs never show
  there, and entries left by earlier versions are removed on the next run.
* Streaming adapts to the network and the phone: a browser that falls behind
  (long queue, or its decoder drops frames) lowers the bit rate and then the
  frame rate (30, 20, 15 fps), which come back up when the network recovers;
  a hot phone caps it at 30 or 20 fps (the browser says so); with no browser
  watching the encoder idles at 10 fps. A hardware encoder is picked
  explicitly, Wi-Fi stays in low-latency mode only while a program streams,
  and pointer and wheel input travel as small binary messages.
* Builds start at a lower CPU priority while the phone is hot, so the IDE
  stays responsive and the phone throttles less. Static web files are
  compressed once at the best gzip level.
* Later: the program's sound in the browser, packages, export and git screens
  in the browser.
* New bundled library: SQLite 3.54.1 (`sqlite3`, static, with FTS5, R*Tree,
  JSON and math functions), linked automatically with the built-in build,
  CMake (`find_package(SQLite3)` also works) and Makefiles. New example: a
  to-do list in the terminal stored in `todo.db`, in C and C++.

## 0.11.1 — terminal start-up fix

* Package installs relocate Termux's whole files directory
  (`/data/data/com.termux/files` → the app's), not only its prefix: scripts
  that name Termux's home, such as termux-tools'
  `profile.d/init-termux-properties.sh`, printed `mkdir: cannot create
  directory '/data/data/com.termux'` every time the terminal opened.
* `ShellSetup.prepare()` rewrites the start-up scripts under `$PREFIX/etc`
  that were installed by 0.11.0.
* Exported apps are unchanged: they carry only the terminal view and the
  program, never bash or Termux packages.

## 0.11.0 — a full terminal: bash and `pkg`

* The terminal starts Termux's bash when it is installed, with a generated
  `--rcfile` that sources the relocated `$PREFIX/etc/profile` (and so
  `bash.bashrc`, `profile.d`) and `~/.bashrc`: history, completion, the
  coloured prompt and command-not-found suggestions work as in Termux.
* The toolchain install also brings bash, coreutils, grep, sed, findutils,
  gawk, diffutils, less, nano, ncurses-utils, procps, tar, gzip, xz, bzip2,
  zip/unzip, curl, ca-certificates and which (`ShellSetup.ESSENTIAL_PACKAGES`).
  Without bash, Android's sh prints a hint to run `pkg setup`.
* `pkg` in the terminal (`install`, `reinstall`, `uninstall`, `update`,
  `upgrade`, `search`, `show`, `list-installed`, `list-all`, `setup`; `apt`
  is an alias): a front end to the app's package manager, run with
  `app_process` from the app's APK (`PackageCli`, `app/cli/PkgMain`), so the
  same SHA-256-checked installs, relocation and toolchain patches apply. It
  replaces termux-tools' `pkg`, which needs apt and dpkg.
* Termux libraries find their files: `TERMINFO` (nano, less, clear, htop),
  `INPUTRC` (readline keys), `SSL_CERT_FILE`/`CURL_CA_BUNDLE` (curl, git,
  CMake downloads) and `GIT_EXEC_PATH` (git over HTTPS) point at the prefix.
* The terminal keeps Android's `ANDROID_*` and class path variables, which
  `app_process` (and so `pkg` and Termux's `am`) needs.
* The installed-packages file is read again when it changed on disk, so the
  Packages screen sees what `pkg` installed.

## 0.10.0 — examples that fit every screen, C++ everywhere, faster builds

* Examples are laid out from the screen size (a unit of 1/360 of the short
  side) instead of fixed pixels: raylib, the 2D and 3D physics toolbars,
  particles, the synthesizer, SDL2/SDL3 and SFML no longer overlap or run off
  small phones, tablets or landscape. LVGL texts wrap, and the widgets demo
  zooms out on narrow screens (`LV_NATIVEFORGE_SCALE_MIN_SIZE(n)`).
* C++ for every template: Vulkan, the LVGL widgets demo and to-do list, the
  synthesizer and the Lua console now come in C++ too. The bundled C
  libraries (SDL, raylib, raygui, LVGL, Lua through `lua.hpp`, Box3D,
  miniaudio, stb, Vulkan) all declare their API `extern "C"`.
* New examples: a snake game (SDL3 renderer, swipe controls, saved best
  score; one source for C and C++) and finger painting (raylib + raygui,
  colours, brush size, undo).
* The built-in build compiles source files on several cores (up to 4) and
  links when all are done; output of each file stays together in the log.
* Library downloads run three at a time while earlier ones are extracted, which
  speeds up the first toolchain install. The project list reads file counts
  and Git status for several projects at once.

## 0.9.1 — layout and security fixes

* Buttons in the home screen, dialogs and Export move to the next line when the
  screen is narrow, instead of breaking their labels letter by letter.
* Package repositories: an archive is installed only when its index gives a
  SHA-256, and only from HTTPS (or the APK, for the bundled index); entries
  without a checksum or over plain HTTP are ignored.
* Git pull and push check every address of the remote they use, as JGit will
  use it: the current branch's remote, push URLs and `url.*.insteadOf`
  rewrites. Projects opened from shared storage bring their own `.git/config`.
* GitHub Actions: the build workflows run with a read-only token.

## 0.9.0 — projects in any folder, LVGL, more examples

* Projects outside NativeForge's storage. "Open folder" on the home screen uses
  the system folder picker; a folder on the phone's storage or an SD card is
  opened and built where it is, through its path, so the compiler, CMake,
  Make, clangd and git work as with workspace projects. New projects can be
  created in such a folder too. This needs the "Files and media" permission
  (`READ/WRITE_EXTERNAL_STORAGE`, legacy storage on target SDK 28; no
  all-files access), asked only when the user opens a folder. Folders from
  other providers (cloud drives) or without the permission can be imported as
  a copy. Linked folders are remembered in `files/linked-projects.json`;
  removing one from the list keeps its files.
* Shared storage is mounted noexec, so external projects build into
  `files/external-builds/<name>-<hash>/`, and programs that Make or Ninja wrote
  into the project folder are copied to `files/run/staged/` before they run.
* LVGL 9.6.0 (MIT) as a static library on the SDL2 driver, built from the
  pinned git tag (commit checked) with the widgets demo, PNG/JPEG/BMP/GIF
  decoders, Tiny TTF, QR codes and barcodes. `lv_nativeforge.h` sets up a
  full screen display scaled to the screen density, touch, keyboard and the
  app's data folder. Qt was considered and left out: its Android port needs
  Java glue, moc and rcc on the device and a very large build.
* Templates: LVGL app (C and C++), and examples for the LVGL widgets demo,
  a to-do list (tabs, chart, saved tasks), a calculator, an OpenGL ES 3 cube
  with GLM on SDL3, a touch synthesizer with SDL3 audio, raylib particles with
  EnTT, a Lua console embedded in C and a JSON address book with
  nlohmann/json. Template sources live as resource files.

## 0.8.0 — search in project

* Search in project (Ctrl+Shift+F, the command palette, the menu or the
  search field in the explorer) looks through every text file of the project,
  including unsaved changes, with match case, whole word and regex options.
  `build/`, `.git` and other tool folders, links, binaries and files over
  4 MB are skipped; results stop at 5000 matches.
* Tapping a result opens the file and selects the match. Replace all edits
  files shown in an editor there (one undo step, left unsaved), files with
  unsaved changes in memory, and rewrites the others on disk. In regex mode
  `$1` and `${name}` insert groups.
* `ProjectSearch` (core/project) holds the search and replace logic, covered
  by `ProjectSearchTest`.


## 0.7.2 — release automation, F-Droid preparation

* Application ID `io.github.deuzivanviana.nativeforge`, based on the source
  repository as F-Droid asks for apps without their own domain. It installs
  as a new app next to test builds of earlier versions.
* `packages/build-android-libs.sh` checks every downloaded source file against
  `packages/sources.sha256` and pins the Box3D tag to its commit. A full run
  from scratch (all libraries, three ABIs) was checked against the committed
  index.
* GitHub Actions: `libs-from-source.yml` rebuilds the libraries as the F-Droid
  recipe does; `release.yml` turns a `v*` tag into a GitHub release with the
  APK built from those libraries.

## 0.7.1 — C++ highlighting fix

* Code after a comment in C++ files was colored as a comment. The VS Code C++
  grammars use regex features that Oniguruma 6.9 accepts but Joni (the engine
  sora-editor uses on Android) rejects: variable-length look-behinds and
  `\s+{1,0}`. tm4e drops such rules, and one of them was the end of `//`
  comments. `tools/textmate-joni-compat.py` rewrites the 45 affected patterns
  with the same meaning; `GrammarJoniTest` compiles every pattern with Joni and
  checks comment boundaries in C and C++.

## 0.7.0 — more graphics libraries, package repositories

* SDL2 2.32.10 with SDL2_image 2.8.12, SDL2_ttf 2.24.0 and SDL2_mixer 2.8.2.
  SDL2 and SDL3 both ship `org.libsdl.app.SDLActivity`, so SDL2's Java glue is
  moved to `org.libsdl.sdl2` and the build script renames the JNI symbols of
  `libSDL2.so` to match; a second host activity runs SDL2 programs. Templates
  in C and C++.
* Dear ImGui 1.92.2b as a static library with the SDL2, SDL3, SDL renderer,
  OpenGL ES 3, Vulkan and Android backends; template: SDL3 + OpenGL ES 3 with
  DPI-scaled fonts.
* Vulkan: NDK r27c headers and a link stub; template: a rotating triangle on
  NativeActivity with SPIR-V shaders embedded in the source (GLSL sources in
  `shaders/`).
* Settings › Package repositories: users add their own `index.json` over HTTPS;
  relative `downloadUrl`s resolve against the index URL; archives are still
  checked against their SHA-256.
* Checked: every new template compiles and links (`-Wl,--no-undefined`) against
  the bundled archives with the NDK clang; not yet run on a device.
* Not done: bgfx. Its build needs its own shader compiler (`shaderc`) built for
  the device as well, and its source archives could not be fetched from this
  build environment. Planned as a separate step.

## 0.6.1 — signing keys and app bundles

* Export › Signing key: create a PKCS#12 keystore (alias, password, name,
  organization, country, validity) or import one made by keytool or Android
  Studio (JKS, PKCS#12, BKS; JKS is read by NativeForge itself because Android
  has no JKS provider). Keys are kept in private storage; passwords can be
  remembered, encrypted with an Android Keystore AES key. Back up writes the
  original file anywhere through the system file picker.
* Export › Package: APK or Android App Bundle. The bundle is built from a
  200 KB skeleton of the runtime template's bundle (proto manifest, resources,
  BundleConfig) plus the dex files and native libraries of the template APK,
  which are identical. The proto manifest is patched like the binary one, the
  native targeting is trimmed to the included ABIs, and the bundle gets a JAR
  signature with MANIFEST.MF first, as jarsigner writes it. Checked with
  `bundletool validate` and `build-apks` (universal and split APKs) and
  `jarsigner -verify`.
* The exporter takes one program per ABI. Building for ABIs other than the
  device's still needs cross sysroots (see Milestone 4).

## 0.6.0 — code intelligence, keyboard, assets, F-Droid

* clangd from the Termux `clang` package: completion (also after `.`, `->`
  and `::`), live errors and warnings in the editor and status bar, go to
  definition (F12), rename (F2) and symbol information. The IDE writes
  `build/.nativeforge/compile_commands.json` for every build system (CMake's
  own database is used when it exists) and a clangd config with the Android
  target and sysroot. clangd restarts by itself up to three times.
* clang-format with the project's `.clang-format` or a style chosen in
  Settings, format document (Shift+Alt+F) and format on save; optional
  clang-tidy diagnostics.
* Physical keyboard and mouse: VS Code shortcuts, command palette, quick open,
  go to line, move/duplicate/delete lines, Ctrl+wheel font zoom, and a split
  editor (Ctrl+\\).
* Asset viewer: images with zoom and pixel mode (TGA decoded by the app),
  sound player, OpenGL ES preview of OBJ, STL, PLY and glTF/GLB models, font
  preview.
* The toolchain download asks for consent first and says where the programs
  come from.
* GPL-3.0-or-later, with the runtime that exported APKs include also under
  zlib (`LICENSE.runtime`). README, fastlane metadata (en-US, pt-BR) and a
  draft F-Droid recipe (`docs/FDROID.md`).
* The 0.5.1–0.5.3 source archives were missing `core/build`; it was restored
  and the 0.5.1 desktop Makefile support re-implemented and tested.

## 0.5.3 — CMake with Ninja on the device, copyable output

* CMake projects failed in the compiler check with `FAILED: [code=127]`: Termux
  builds ninja, make and cmake with `/data/data/com.termux/files/usr/bin/sh`
  compiled in (ninja runs every command through it, cmake writes it as
  `SHELL =` into Makefiles), and that file does not exist outside Termux.
  `TermuxShellPatch` rewrites the string in those binaries, in place and with
  the same length, to `/////////////////////////system/bin/sh` before each
  build; `usr/bin/sh` links to `/system/bin/sh` for relocated scripts.
* The build output can be selected (long press and drag) and the panel's copy
  button copies the whole output or the problems list.

## 0.5.2 — toolchain install on a fresh install

* Installing the toolchain on a new install failed with "Packages 'clang',
  'lld'... were not found": at start-up only the bundled library index is read
  (to update bundled libraries), and the installer took that non-empty list as
  the full catalog, so the Termux index was never downloaded. The package
  manager now tracks which sources were read, reads the missing ones before
  installing, and reports a failed download as a network problem.

## 0.5.1 — desktop Makefiles

* Makefiles written for desktop systems build unchanged: `gcc`, `g++`, `cc`,
  `c++`, `clang` and `clang++` are NativeForge scripts during Make and Ninja
  builds (and `CC`/`CXX` point at them). They run clang with the Android
  target, put the project's libraries ahead of vendored `third-party/` copies,
  drop desktop-only libraries (`-lGL`, `-lX11`, `-lpthread`...) and, for
  graphical runtimes, link a shared library whatever the output is called
  (`app.elf`).
* Programs are recognized by their ELF header instead of their file name, and
  the last linked program is remembered, so a Make build with nothing to
  relink still runs.

## 0.5.0 — git, any build system, 3D

* Build systems are independent: built-in, CMake (Ninja or Makefiles), Make,
  Ninja. Cloned projects are detected; Build settings changes target, arguments,
  program file and source folder.
* Clone a project from an HTTPS git URL; the explorer's Changes tab shows
  status and diffs and can commit, discard, pull and push.
* Explorer: no longer opened by horizontal swipes while scrolling code (optional
  in Settings), collapsible folders, file icons, rename/delete/new folder,
  docked on wide screens.
* "3D physics playground" example (raylib + Box3D + raygui); examples have
  their own section in New project.
* Slimmer launcher icon (with a monochrome layer), richer project cards,
  Settings redesigned with the app's form cards.
* Security pass, see [SECURITY.md](SECURITY.md).

## 0.4.0 — projects with many libraries

* raylib linked in 0.3.0 only for new installs: install metadata is stored at
  install time. Bundled packages whose archive changed are now reinstalled
  automatically, and `libraylib.a` carries a `__real_fopen` fallback.
* New bundled libraries: SDL3_image, SDL3_ttf, SDL3_mixer, Box2D, Lua, raygui,
  GLM, EnTT, nlohmann/json, stb, miniaudio.
* More › Libraries manages a project's packages and extra flags; transitive
  dependencies are linked in the right order; library headers are `-isystem`.
* "Physics game" template: raylib + Box2D + raygui.

## 0.3.0 — fixes from the first device test

* raylib programs closed at start: raylib 6 wraps fopen() and needs
  `-Wl,--wrap=fopen` at the final link; the package index now adds it.
* OpenGL ES template: Termux removes the EGL/GLES headers, so a bundled
  `opengles` package provides them; `-lm` is always linked.
* Graphical programs link with `-Wl,--no-undefined`, so a missing symbol fails
  the build instead of closing the window, and start-up errors from the runner
  show in the output panel (More › Program log shows the app's logcat).
* Templates: language (C/C++), standard and build system chosen per project.
* New project dialog and all dialogs redesigned; export screen with icon,
  orientation, full screen, keep screen on, assets, release/debug, arguments.

## 0.2.0 — usability pass

* Compact, VS Code-like layout across every screen; black default theme.
* 11 app themes and 15 editor themes (TextMate), chosen in Settings.
* Editor shortcut bar: undo/redo, tab, caret moves, line start/end, comment,
  duplicate line, select all, clipboard, snippets; find and replace.
* Settings screen; black terminal in the IDE and in exported APKs.

## Milestone 0 — architecture and skeleton

Done:
* Modular Gradle build with convention plugins, version catalog and CI.
* Project model (`nativeforge.json`) and 8 templates: console C/C++, CMake,
  SDL3, raylib, SFML, OpenGL ES (SDL2 removed in 0.2.0).
* Clang toolchain description, incremental single-folder build system,
  CMake + Ninja build system, clang/lld/CMake diagnostics parser.
* Package manager: Termux APT source, JSON index source, dependency resolver,
  `.deb`/tar/zip extraction with path-traversal protection, prefix relocation.
* APK export pipeline: binary manifest patcher, assembler, apksig signing.
* Editor (Sora + TextMate), console activity (Termux terminal), NativeActivity
  runner with native shim, runtime template app.
* Screens: projects, workspace (files, tabs, build output, problems),
  packages, export.

Not verified yet: the full on-device flow (toolchain install → build → run →
export) has only been checked by unit tests and CI compilation.

## Milestone 1 — first end-to-end run on a device

* Install the toolchain on a real arm64 device and fix relocation gaps.
* Run the console templates; tune terminal input and environment.
* ~~Settings screen (font size, theme, editor options).~~ Done in 0.2.0.
* Import/export projects to shared storage (Storage Access Framework).

## Milestone 2 — graphical libraries

* Done in 0.2.0: `packages/build-android-libs.sh` builds SDL3, raylib, SFML and
  native-app-glue with the NDK for arm64-v8a, armeabi-v7a and x86_64; the
  archives and index ship inside the IDE APK; SDL3 host activity with matching
  Java glue. SDL2 was dropped in favour of SDL3.
* Next: run that script in CI, satellite libs (SDL3_image/ttf/mixer, glm,
  box2d), and verify every graphical template on a real device.

## Milestone 3 — editor intelligence

* Done in 0.6.0 (clangd completion, diagnostics, definition, rename, hover,
  compile database, clang-format).
* Done after 0.15.3: find references and parameter hints (signature help).
* Next: code actions (quick fixes).

## Milestone 4 — export polish

* Done: custom app icon, bundling a project `assets/` folder (0.4/0.5), user
  keystores and app bundles (0.6.1).
* Next: more ABIs per APK/AAB. The exporter already packs one program per ABI;
  the build needs a sysroot per extra ABI (crt objects, libc stubs, libc++ and
  compiler-rt builtins from the NDK or Termux), clang run without the device's
  `clang.cfg` (`--no-default-config`), package archives installed per ABI, and
  build folders per ABI.

## Later

lldb debugger integration, project search/replace, more templates
(bgfx, GLFW-style wrappers), Meson, git blame and cherry-pick.
