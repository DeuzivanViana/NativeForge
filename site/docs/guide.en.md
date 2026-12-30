# Creating projects for NativeForge {#top}

NativeForge is an Android IDE that compiles C and C++ on the phone with clang, runs the result in a terminal or full screen, and exports it as an APK, an app bundle (AAB) or a web page. This guide has everything a person or an AI assistant needs to write a project for it. It describes the development version that follows {{VERSION}}: if a library or template named here is missing in your app, update the app.

## Quick facts

* A project is a folder with a `nativeforge.json`, sources in `src/`, optional headers in `include/` and optional files in `assets/`.
* Languages: C (`c99` to `c23`) and C++ (`c++17` to `c++23`), compiled by clang for Android with Android's own C library (Bionic) and libc++.
* No Java, Kotlin, Gradle, `AndroidManifest.xml` or Android SDK. Android's Java-only features are C functions of the `android-bridge` library.
* A console program is an executable with `main()`. A graphical program is a shared library that a ready-made activity loads; with SDL, raylib, SFML, LVGL, Slint and Allegro you still write a normal `main()`.
* Libraries are package names in `nativeforge.json`. The bundled ones need no internet and are linked without any flags.
* Programs run on Android 8 or newer, on the processor of the phone that built them: usually 64-bit ARM (`arm64-v8a`), or 32-bit ARM (`armeabi-v7a`) with that edition of the IDE.

## For AI assistants

To have an assistant write a project, give it this page, or [the same guide as one text file]({{MARKDOWN}}), together with what you want. An assistant that follows these rules produces projects that build the first time:

1. Deliver every file in full, with its path, starting with `nativeforge.json`. Leave no `...` or "the rest stays the same".
2. Choose the runtime first, then the packages. Use the tables below; do not invent package names or `nativeforge.json` keys.
3. Prefer `"buildSystem": "single"`. It compiles everything under `src/`, so there is no build script to get wrong.
4. Use the exact library versions in the table below. SDL3, SFML 3, Box2D 3 and EnTT 4 differ from what most tutorials show.
5. Take the screen size at run time and scale to it. Design for touch, and handle the Back button.
6. Read files the way [Files, assets and saves](#files) says. This is the most common reason a program works in one place and not in the other.
7. Do not use X11, GLFW, GLUT, GTK, Qt, desktop OpenGL (`GL/gl.h`), `system()` calls to desktop tools, or absolute desktop paths.
8. Before answering, go through the [checklist](#checklist).

## From files to a running program

There are three ways to get a project into the app:

* **New project** on the home screen makes one from a template. Then replace or add files in the explorer.
* **Clone** downloads a git repository over HTTPS. This is the easiest way for a project written elsewhere: push it to GitHub, GitLab or Codeberg and clone it. Submodules are not downloaded.
* **Open folder** uses a folder of the phone's storage, such as an extracted `.zip`. It needs access to files, which the app asks for.

The compiler is downloaded once (about 170 MB) from the home screen. Then **Build and run** (F5 on a keyboard) installs missing packages, compiles and starts the program. The first build of a cloned or opened project shows what it will run and asks whether you trust it.

Errors appear in the output panel, and the Problems tab leads to the line. What a graphical program prints with `printf`, `std::cout`, `SDL_Log` or `TraceLog`, and native crashes, are in **Program log** in the menu.

## Project layout

```text
my_game/
├── nativeforge.json     configuration; required for a project written by hand
├── src/                 every .c, .cpp, .cc, .cxx, .c++ and .s file here is compiled, also in subfolders
│   ├── main.cpp         exactly one main()
│   └── player.cpp
├── include/             optional headers; on the include path, like src/
├── assets/              optional pictures, sounds, fonts and data; copied into exported apps
├── tests/               not compiled by the built-in build
├── .gitignore           should contain build/
└── build/               written by the IDE; never deliver or commit it
```

Folders called `build`, `out`, `CMakeFiles` and `node_modules`, and hidden ones, are skipped when looking for sources.

A project name has letters, digits, spaces, `.`, `_` and `-`, starts with a letter or digit, and has at most 64 characters.

## nativeforge.json

Only `name` is required; everything else has a default. Unknown keys are ignored, but a wrong value (such as `"runtime": "raylib"`) makes the whole file invalid. If the file is missing when a folder is opened or cloned, NativeForge guesses it from the build script and the `#include` lines.

A complete example with the keys used most:

```json
{
    "name": "my_game",
    "language": "cpp",
    "standard": "c++20",
    "buildSystem": "single",
    "runtime": "sdl3",
    "packages": ["sdl3", "sdl3-image", "glm"],
    "export": {
        "appName": "My Game",
        "packageId": "com.example.mygame",
        "versionName": "1.0",
        "versionCode": 1,
        "orientation": "landscape",
        "permissions": ["android.permission.INTERNET"]
    }
}
```

| Key | Values | Default | Meaning |
| --- | --- | --- | --- |
| `name` | text | required | Project name. |
| `language` | `c`, `cpp` | `cpp` | Main language. C and C++ files can be mixed. |
| `standard` | `c99` `c11` `c17` `c23`, `c++17` `c++20` `c++23` | `c17` or `c++20` | Standard of the main language. Files of the other language use its default. |
| `buildSystem` | `single`, `cmake`, `make`, `ninja`, `meson` | `single` | See [Build systems](#build). |
| `runtime` | `console`, `sdl3`, `sdl2`, `native_activity` | `console` | See [Runtimes](#runtimes). |
| `packages` | list of names | `[]` | Libraries, by [package name](#packages). What they depend on comes along. |
| `sourceDir` | folder | `src` | Where the built-in build looks for sources; `.` is the project folder. |
| `compilerFlags` | list | `[]` | Extra flags, one per item: `["-Wall", "-DDEBUG_DRAW=1"]`. |
| `linkerFlags` | list | `[]` | Extra flags, for example Android libraries: `["-landroid", "-llog"]`. |
| `precompiledHeader` | file or `null` | `null` | A header with the big includes, compiled once (`src/pch.h`). Built-in build only. |
| `runArguments` | list | `[]` | Arguments for `main()`. raylib and SFML programs do not receive them. |
| `buildJobs` | number or `null` | `null` | Files compiled at the same time; `null` decides by cores and memory. |
| `compilerCache` | `true`, `false` | `true` | Use ccache when it is installed. |
| `cmakeTarget` | target | `main` | CMake target to build; `""` builds all. |
| `runTarget` | target | `""` | Target to run when it is another one (CMake, Meson). |
| `cmakeGenerator` | `ninja`, `makefiles` | `ninja` | CMake generator. |
| `cmakeOptions` | object | `{}` | `-D` options of CMake: `{"BUILD_TESTS": "OFF"}`. |
| `cmakePreset`, `cmakeReleasePreset` | preset | `""` | Configure presets of `CMakePresets.json`; the second is for exports. |
| `mesonOptions` | object | `{}` | `-D` options of `meson setup`. |
| `buildTarget` | target | `""` | Target of Make, Ninja or Meson. |
| `buildArguments` | list | `[]` | Extra arguments for make, ninja or `cmake --build`. |
| `artifactPath` | file or `null` | `null` | The program the build writes, when it is not found by itself (Make, Ninja). |
| `performanceOverlay` | `true`, `false` | `false` | Show FPS, CPU and memory over the program in the IDE. |
| `readOnly` | `true`, `false` | `false` | The IDE does not change the sources. |
| `tabWidth` | 1 to 16 or `null` | `null` | Spaces per indentation step; `null` follows the settings. |
| `appearance` | `{"icon": "gamepad", "color": "blue"}` | `auto` | Icon and colour in the project list. |
| `widget` | `{"image": "widget-icon.png"}` | none | Picture of the home screen widget. |
| `export` | object | made from `name` | See below. |

If `export` is present, `appName` and `packageId` are required in it:

| Key in `export` | Values | Default | Meaning |
| --- | --- | --- | --- |
| `appName` | text | required | Name under the icon. |
| `packageId` | `com.example.game` | required | Unique id; keep it for updates. |
| `versionName`, `versionCode` | text, number | `1.0`, `1` | Raise `versionCode` with every update. |
| `orientation` | `unspecified`, `portrait`, `landscape`, `sensor_portrait`, `sensor_landscape`, `full_sensor` | `unspecified` | Also used when running from the IDE. |
| `immersive` | `true`, `false` | `true` | Hide the system bars. Also used in the IDE. |
| `keepScreenOn` | `true`, `false` | `false` | Keep the screen lit. Also used in the IDE. |
| `iconPath` | image or `null` | `null` | Launcher icon, relative to the project. |
| `iconFill` | `true`, `false` | `true` | Fill the icon shape, or fit inside it. |
| `bundleAssets` | `true`, `false` | `true` | Copy `assets/` into the app. |
| `releaseBuild` | `true`, `false` | `true` | Optimised (`-O2`) instead of debug. |
| `format` | `apk`, `aab` | `apk` | App bundle for Google Play. |
| `permissions` | list | `[]` | Full Android names; see [Permissions](#permissions). |
| `targetSdk` | 28 to 36 | 36 | Android version whose rules the app follows. |
| `signingKeyId`, `abis` | | | Managed by the IDE; leave them out. |

## Runtimes

The runtime decides how the program is started. It must match the graphics library:

| `runtime` | Use it for | Entry point |
| --- | --- | --- |
| `console` | terminal programs, ncurses | `main()` in an executable |
| `sdl3` | SDL3 (also with Dear ImGui, OpenGL ES or Vulkan) and Slint | `main()` with `#include <SDL3/SDL_main.h>` in that file |
| `sdl2` | SDL2, LVGL and Allegro 5 | `int main(int argc, char *argv[])` after `#include <SDL.h>` (Allegro: `<allegro5/allegro.h>`) |
| `native_activity` | raylib, SFML, or plain OpenGL ES and Vulkan with `native-app-glue` | `main()` with raylib and SFML; `android_main(struct android_app *)` with `native-app-glue` (`extern "C"` in C++) |

A graphical program has no terminal: use the program log instead of `std::cin`. When `main()` returns, the program closes. Each run starts a new process, and a crash does not affect the IDE.

## Libraries (packages) {#packages}

Put the name of the first column in `packages`. The includes below work as written, with no `-I`, `-L` or `-l` flags.

{{PACKAGES}}

Worth knowing:

* **SDL2 and SDL3 cannot be mixed** in one program. The add-ons follow: `sdl3-image` with `sdl3`, `sdl2-image` with `sdl2`.
* **Dear ImGui** needs the backend's library too: `["sdl3", "imgui", "opengles"]`, with `imgui_impl_sdl3.h` and `imgui_impl_opengl3.h`, and `"#version 300 es"`.
* **SFML 3** needs C++17: `sf::Event` is read with `getIf`, positions are `sf::Vector2f`, `sf::Font` and `sf::Texture` are passed to the constructors.
* **Box2D 3** is a C API with ids (`b2CreateWorld`), not the classes of 2.4.
* **EnTT 4** needs C++20.
* **Lua** from C++ is `#include <lua.hpp>`.
* **Single-header libraries** need their implementation in exactly one `.cpp` or `.c`: `#define RAYGUI_IMPLEMENTATION`, `#define STB_IMAGE_IMPLEMENTATION`, `#define MINIAUDIO_IMPLEMENTATION`.
* **OpenGL** is OpenGL ES: `#include <GLES3/gl3.h>` with `opengles`, shaders with `#version 300 es` and `precision mediump float;`. raylib uses OpenGL ES 2, so its shaders are `#version 100`.
* **Slint** compiles each `.slint` file under `src/`: `app.slint` gives `#include "app.h"`. Call `slint_nativeforge::init()` from `<slint_nativeforge.h>` first.
* **LVGL** opens the screen with `lv_nativeforge_init(LV_NATIVEFORGE_SCALE_PIXELS)` and runs with `lv_nativeforge_run()`, from `lv_nativeforge.h`.

### The Android NDK

The NDK's C libraries are there too, with a linker flag in `linkerFlags`: `-landroid` (sensors, assets), `-llog`, `-lcamera2ndk`, `-lmediandk`, `-lOpenSLES`. The code compiles for API level 24. A function of a newer level must be looked up with `dlsym()`.

### Termux packages

Any package of the [Termux](https://packages.termux.dev) repository can also be listed. It is downloaded, and needs its flag in `linkerFlags`, such as `"-lcurl"` for `libcurl`. Use these only for programs that run inside the IDE: they are not copied into exported apps.

### Other libraries

Copy the source of a library into the project, for example `src/third_party/name/`, if it is plain C or C++ and its license allows it. Remove its tests and examples, because every source under `src/` is compiled.

## Files, assets and saves {#files}

The program starts in the project folder in the IDE, and in the app's private folder once exported, where `assets/` was copied. So `assets/level1.txt` is right in both places, for functions that follow the current folder. Not all do:

| You use | For a file in `assets/` |
| --- | --- |
| `fopen`, `std::ifstream`, `std::filesystem`, stb, Lua, Allegro | `"assets/x"` works |
| raylib (`LoadTexture`, `LoadSound`, `LoadModel`...) | `"assets/x"` works |
| SDL3 and SDL2 (`IMG_Load`, `TTF_OpenFont`, `SDL_LoadFile`...) | **Use a full path.** A relative one fails when run from the IDE. See `assetPath` in the [SDL3 example](#example-sdl3) |
| SFML (`loadFromFile`, `openFromFile`) | **Read the file yourself** and use `loadFromMemory` or `openFromMemory`. See the [SFML example](#example-sfml) |

File names distinguish upper and lower case. Treat `assets/` as read-only: an update of the app replaces it.

**Saves and settings.** Use a private folder:

* raylib: `SaveFileText("my-game-save.txt", ...)` and `LoadFileText` with the same plain name.
* SDL: a folder of your own inside `SDL_GetPrefPath()`; see `savePath` in the SDL3 example.
* Console: a plain relative name, such as `save.txt`.

Programs run from the IDE share the IDE's private folder, so give the files a name of their own.

**Fonts.** `/system/fonts/Roboto-Regular.ttf` exists on practically every phone. Put a font in `assets/` when the look matters, and check its license.

**Documents, Download and other shared folders** use paths such as `/storage/emulated/0/Download/x.txt` and need a permission. To let the user pick or save one file, `nf_file_pick` and `nf_file_save` of `android-bridge` need none.

## Build systems {#build}

**`single` (built-in)** compiles every source under `src/` and links the packages. It needs no script. Debug builds use `-O0 -g`; exports use `-O2`.

**`cmake`** runs your `CMakeLists.txt` with Ninja. The target named in `cmakeTarget` must be an executable for `console` and a `SHARED` library for the other runtimes. NativeForge sets these variables:

| Variable | Contents |
| --- | --- |
| `NATIVEFORGE` | `ON` inside NativeForge |
| `NATIVEFORGE_RUNTIME` | `CONSOLE`, `SDL3`, `SDL2` or `NATIVE_ACTIVITY` |
| `NATIVEFORGE_LIBRARIES` | the packages' libraries, for `target_link_libraries()` |
| `NATIVEFORGE_INCLUDE_DIRS` | the packages' header folders |

The compiler, flags and packages are already applied to every target, and `find_package()` also finds the packages that ship CMake files. Do not set a toolchain file, compiler or architecture. See the [CMake example](#example-cmake). **Run tests** in the menu runs CTest.

**`make`** runs the `Makefile` with `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` and `LDLIBS` set for Android and the packages. Use those variables and add to them with `+=`. Set `artifactPath` to the program it writes.

**`meson`** runs `meson.build`, and **`ninja`** runs a `build.ninja` of your own. Meson downloads Python the first time.

In any of them, the code can test `#ifdef NATIVEFORGE`, and `NATIVEFORGE_RUNTIME_CONSOLE`, `NATIVEFORGE_RUNTIME_SDL3`, `NATIVEFORGE_RUNTIME_SDL2` or `NATIVEFORGE_RUNTIME_NATIVE_ACTIVITY`. `__ANDROID__` is defined too.

## Phone screens, touch and life cycle

* **Size.** Ask the library for the size in pixels in every frame: the phone can be turned, and split screen changes it. Work in a unit such as `min(width, height) / 360`, not in fixed pixels.
* **Edges.** Cameras and rounded corners cover the borders. Keep buttons and text about 24 to 40 units away from them. SDL3 tells the exact area with `SDL_GetWindowSafeArea()`.
* **Touch.** One finger also works as the mouse in raylib and SDL. For several fingers use `GetTouchPointCount()` in raylib, `SDL_EVENT_FINGER_*` in SDL3 and `sf::Event::Touch*` in SFML. There is no hover and no right button. Make touch targets at least 48 units wide.
* **Keyboard.** Show the phone's keyboard with `SDL_StartTextInput(window)`. In raylib, ask for text with `nf_dialog_input` of `android-bridge`.
* **Back.** raylib gives it as `KEY_BACK` and does nothing by itself. SDL gives it as `SDLK_AC_BACK` after `SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1")`.
* **Going to the background.** Android may end an app that is not on the screen without warning. Save when something changes, or on `SDL_EVENT_WILL_ENTER_BACKGROUND` (receive it with `SDL_AddEventWatch`), and not only at the end of `main()`.
* **Time.** Move things by the time of the frame (`GetFrameTime()`, `SDL_GetTicks()`): screens run at 60, 90 or 120 Hz.
* **Battery and heat.** Use vertical sync or a frame limit. Load files and do long work in a `std::thread`, but call the graphics library from the main thread only.

## Android features from C and C++ {#android}

The package `android-bridge` gives graphical programs dialogs, the file picker, speech and dictation, notifications, location, fingerprint, vibration, clipboard, battery, torch, sharing, permissions, shared storage, installed apps and encrypted secrets. Include `<nf/android.h>` in C or `<nf/android.hpp>` in C++17.

What takes time never blocks: you give the request a number, and the answer is an event with the same number, read with `nf_poll_event` (`nf::poll`) once per frame. In a console program every function answers `NF_UNAVAILABLE`. All functions are in the [reference](#bridge); a complete program is in the [Android example](#example-android).

NFC and Bluetooth have older helpers in the program's host, called through JNI: see the templates `sdl3-nfc` and `raylib-bluetooth`. For any other Java API, `<nf/jni.h>` gives the `JNIEnv` and the activity.

## Permissions

Two steps: declare it in `export.permissions`, and ask the user while the program runs with `nf_permission_request` (or `SDL_RequestAndroidPermission`). Exported apps also ask for the declared ones when they start. When you run from the IDE, the IDE's own declarations count, but the question is still needed. A refused permission must not end the program.

| Feature | Names for `permissions` |
| --- | --- |
| Internet, sockets | `android.permission.INTERNET`, `android.permission.ACCESS_NETWORK_STATE` |
| Camera | `android.permission.CAMERA` |
| Microphone | `android.permission.RECORD_AUDIO` |
| Location | `android.permission.ACCESS_FINE_LOCATION`, `android.permission.ACCESS_COARSE_LOCATION` |
| Vibration | `android.permission.VIBRATE` |
| Motion sensors above 200 Hz | `android.permission.HIGH_SAMPLING_RATE_SENSORS` |
| Running with the screen off | `android.permission.WAKE_LOCK` |
| NFC | `android.permission.NFC` |
| Notifications | `android.permission.POST_NOTIFICATIONS` |
| Fingerprint and face | `android.permission.USE_BIOMETRIC` |
| Bluetooth (scanning also needs Location) | `android.permission.BLUETOOTH`, `android.permission.BLUETOOTH_ADMIN`, `android.permission.BLUETOOTH_SCAN`, `android.permission.BLUETOOTH_CONNECT` |
| Shared storage up to Android 10 | `android.permission.READ_EXTERNAL_STORAGE`, `android.permission.WRITE_EXTERNAL_STORAGE` |
| All files, Android 11 and newer | `android.permission.MANAGE_EXTERNAL_STORAGE` |
| Installing APKs | `android.permission.REQUEST_INSTALL_PACKAGES` |
| Listing and uninstalling apps | `android.permission.QUERY_ALL_PACKAGES`, `android.permission.REQUEST_DELETE_PACKAGES` |

## Exporting

**Export** in the menu makes the final app:

* **APK** installs directly. **AAB** is what Google Play asks for. Both contain the program for the processor of this phone only. Keep the signing key: updates need the same one.
* **Android Studio project** is a zip with a Gradle project that builds the same app on a computer, for arm64, 32-bit ARM and x86_64: open it in Android Studio or run `./gradlew assembleRelease bundleRelease`. It downloads the libraries by itself. The signing key is not in it (back it up in Export and fill in `keystore.properties`). Termux packages and Cython do not go along, and `make` and `ninja` projects need Linux, macOS or WSL.
* **Web page** turns a console program into one HTML file with WebAssembly. It can use the C and C++ standard libraries, header-only packages (`glm`, `nlohmann-json`, `stb`, `entt`) and ncurses. It cannot use graphical runtimes, compiled packages, threads or sockets.

The notices of the libraries go into the exported app. The project itself can have any license, as long as it respects those of its libraries: Slint, for one, is GPLv3 or its own royalty-free license.

## Complete examples

Each one is a whole project: create the files with these paths and build.

### Console program with two files {#example-console}

{{PROJECT console}}

### raylib: a small game {#example-raylib}

{{PROJECT raylib}}

### SDL3: fingers, picture and text {#example-sdl3}

{{PROJECT sdl3}}

### SFML 3: font and picture {#example-sfml}

{{PROJECT sfml}}

### Android: dialog, notification and vibration {#example-android}

{{PROJECT android}}

### CMake project {#example-cmake}

It also builds on a computer that has raylib installed.

{{PROJECT cmake}}

## Templates and larger examples {#templates}

All of these are in **New project**, and their code can be read in the repository. They are the best reference for each library.

{{TEMPLATES}}

## Common errors {#errors}

| Message or symptom | Cause and fix |
| --- | --- |
| `No C/C++ source files found` | The sources are not in `src/`. Move them, or set `sourceDir`. |
| `Invalid nativeforge.json` | Broken JSON (comments and trailing commas are not allowed), a wrong value, or `export` without `appName` and `packageId`. |
| `fatal error: 'x.h' file not found` | The package is missing in `packages`, or the include is not the one in the table. |
| `undefined symbol: SDL_main` or the window closes at once | `#include <SDL3/SDL_main.h>` is missing in the file with `main()`, or `main` does not take `(int, char *[])`. |
| `undefined symbol: main` or `android_main` | The runtime does not match the library, or no file has `main()`. |
| `duplicate symbol: main` | Two files under `src/` have a `main()`, often a test or example of a library. |
| `duplicate symbol` of a single-header library | Its `..._IMPLEMENTATION` is defined in more than one file. |
| `undefined symbol: ASensor...` or `__android_log_print` | Add `-landroid` or `-llog` to `linkerFlags`. |
| CMake says the target is an executable, but the runtime needs a shared library | Use `add_library(main SHARED ...)` when `NATIVEFORGE` is set. |
| Black screen, or a picture does not load only in the IDE | A relative path with SDL or SFML. See [Files, assets and saves](#files). |
| Works in the IDE, the exported app closes | A Termux package, a permission that is not declared, or a file outside `assets/`. |
| Nothing is printed | Graphical programs print to **Program log**. In the terminal, flush a line without `\n`: `std::flush`. |

## Checklist

* `nativeforge.json` is valid JSON with only the keys above, and `runtime` matches the library.
* Every library used is in `packages`, with the exact name, and its API is the version in the table.
* There is exactly one `main()`, in `src/`, in the form the runtime asks for.
* Every included file exists in the project or belongs to a listed package.
* Assets are read as [Files, assets and saves](#files) says, and a missing one does not crash the program.
* Sizes follow the screen, touch works without a keyboard, and Back does something sensible.
* Saves use a private folder. Permissions are declared, asked for, and may be refused.
* No desktop-only library, header or path is left.

## android-bridge reference {#bridge}

These are the library's own headers, word for word. `<nf/android.h>` includes all of them except `nf/jni.h`, and `<nf/android.hpp>` wraps them in C++.

{{BRIDGE}}
