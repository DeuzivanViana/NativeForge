package io.nativeforge.core.project.template

/**
 * How a bundled library is found outside NativeForge, so the CMakeLists.txt and Makefile
 * that templates generate also build on desktop Linux, macOS and Windows.
 *
 * Inside NativeForge none of this is used: the build passes `NATIVEFORGE` and the libraries
 * from More › Libraries itself. Elsewhere the generated files take a "desktop" branch that
 * finds the same libraries with `find_package()` (CMake) or `pkg-config` (Make), as installed
 * by apt, dnf, pacman, Homebrew, MSYS2 or vcpkg.
 */
internal data class DesktopLibrary(
    /** CMake lines that find the library (`find_package`, `find_path`, `FetchContent`...). */
    val cmakeFind: List<String> = emptyList(),
    /** Arguments for `target_link_libraries()`: imported targets or variables. */
    val cmakeLink: List<String> = emptyList(),
    /** Extra folders for `target_include_directories()`. */
    val cmakeIncludes: List<String> = emptyList(),
    /** Preprocessor definitions the bundled build passes too. */
    val defines: List<String> = emptyList(),
    /** pkg-config modules for the Makefile; an entry may be a Make expression. */
    val pkgConfig: List<String> = emptyList(),
    /** Plain linker flags for libraries without a pkg-config file. */
    val makeLibs: List<String> = emptyList(),
    /** A short note written above the lines, when the library needs explaining. */
    val note: String? = null,
)

internal object DesktopLibraries {

    /** pkg-config modules of Allegro and the add-ons NativeForge bundles. */
    private val ALLEGRO_MODULES = listOf(
        "allegro-5", "allegro_main-5", "allegro_primitives-5", "allegro_font-5", "allegro_ttf-5",
        "allegro_image-5", "allegro_audio-5", "allegro_acodec-5", "allegro_color-5", "allegro_memfile-5",
    )

    private fun sdlAddon(cmakeName: String, pkg: String) = DesktopLibrary(
        cmakeFind = listOf("find_package($cmakeName REQUIRED CONFIG)"),
        cmakeLink = listOf("$cmakeName::$cmakeName"),
        pkgConfig = listOf(pkg),
    )

    private fun header(variable: String, file: String, note: String) = DesktopLibrary(
        cmakeFind = listOf("find_path($variable $file HINTS ${'$'}{CMAKE_CURRENT_SOURCE_DIR}/include REQUIRED)"),
        cmakeIncludes = listOf("${'$'}{$variable}"),
        note = note,
    )

    /** Every bundled package a desktop build can find, by package name. */
    val byPackage: Map<String, DesktopLibrary> = mapOf(
        "sdl3" to sdlAddon("SDL3", "sdl3"),
        "sdl3-image" to sdlAddon("SDL3_image", "sdl3-image"),
        "sdl3-ttf" to sdlAddon("SDL3_ttf", "sdl3-ttf"),
        "sdl3-mixer" to sdlAddon("SDL3_mixer", "sdl3-mixer"),
        "sdl2" to DesktopLibrary(
            cmakeFind = listOf("find_package(SDL2 REQUIRED CONFIG)"),
            // SDL2main provides WinMain on Windows and must come first.
            cmakeLink = listOf("${'$'}<TARGET_NAME_IF_EXISTS:SDL2::SDL2main>", "SDL2::SDL2"),
            pkgConfig = listOf("sdl2"),
        ),
        "sdl2-image" to sdlAddon("SDL2_image", "SDL2_image"),
        "sdl2-ttf" to sdlAddon("SDL2_ttf", "SDL2_ttf"),
        "sdl2-mixer" to sdlAddon("SDL2_mixer", "SDL2_mixer"),
        "raylib" to DesktopLibrary(
            cmakeFind = listOf("find_package(raylib REQUIRED)"),
            cmakeLink = listOf("raylib"),
            pkgConfig = listOf("raylib"),
        ),
        "raygui" to header("RAYGUI_INCLUDE_DIR", "raygui.h", "raygui is one header: install it or put raygui.h in include/."),
        "sfml" to DesktopLibrary(
            cmakeFind = listOf("find_package(SFML 3 REQUIRED COMPONENTS Graphics Window System Audio Network)"),
            cmakeLink = listOf("SFML::Graphics", "SFML::Window", "SFML::System", "SFML::Audio", "SFML::Network"),
            pkgConfig = listOf("sfml-graphics", "sfml-window", "sfml-system", "sfml-audio", "sfml-network"),
        ),
        "allegro" to DesktopLibrary(
            cmakeFind = listOf(
                "find_package(PkgConfig REQUIRED)",
                "pkg_check_modules(ALLEGRO REQUIRED IMPORTED_TARGET ${ALLEGRO_MODULES.joinToString(" ")})",
            ),
            cmakeLink = listOf("PkgConfig::ALLEGRO"),
            pkgConfig = ALLEGRO_MODULES,
            note = "Allegro 5 through pkg-config: liballegro5-dev and the liballegro-*5-dev add-ons, or Homebrew's or MSYS2's allegro.",
        ),
        "opengles" to DesktopLibrary(
            cmakeFind = listOf("find_library(GLESV2_LIBRARY NAMES GLESv2 libGLESv2 REQUIRED)"),
            cmakeLink = listOf("${'$'}{GLESV2_LIBRARY}"),
            pkgConfig = listOf("glesv2"),
            note = "OpenGL ES 3: Mesa on Linux; ANGLE on Windows and macOS.",
        ),
        "vulkan" to DesktopLibrary(
            cmakeFind = listOf("find_package(Vulkan REQUIRED)"),
            cmakeLink = listOf("Vulkan::Vulkan"),
            pkgConfig = listOf("vulkan"),
        ),
        "box2d" to DesktopLibrary(
            cmakeFind = listOf(
                "find_package(box2d 3 QUIET)",
                "if(NOT box2d_FOUND)",
                "  include(FetchContent)",
                "  set(BOX2D_SAMPLES OFF CACHE BOOL \"\")",
                "  set(BOX2D_UNIT_TESTS OFF CACHE BOOL \"\")",
                "  FetchContent_Declare(box2d GIT_REPOSITORY https://github.com/erincatto/box2d.git GIT_TAG v3.2.0 GIT_SHALLOW TRUE)",
                "  FetchContent_MakeAvailable(box2d)",
                "endif()",
            ),
            cmakeLink = listOf("box2d::box2d"),
            makeLibs = listOf("-lbox2d"),
            note = "Box2D 3 (C API): an installed Box2D 3 (vcpkg, Homebrew...) or, where the system has only 2.4, " +
                "the same release downloaded and built by CMake (v3.2.0).",
        ),
        "box3d" to DesktopLibrary(
            cmakeFind = listOf(
                "include(FetchContent)",
                "set(BOX3D_SAMPLES OFF CACHE BOOL \"\")",
                "set(BOX3D_UNIT_TESTS OFF CACHE BOOL \"\")",
                "set(BOX3D_BENCHMARKS OFF CACHE BOOL \"\")",
                "FetchContent_Declare(box3d GIT_REPOSITORY https://github.com/erincatto/box3d.git GIT_TAG v0.1.0 GIT_SHALLOW TRUE)",
                "FetchContent_MakeAvailable(box3d)",
            ),
            cmakeLink = listOf("box3d"),
            makeLibs = listOf("-lbox3d"),
            note = "Box3D is not packaged yet: CMake downloads and builds the same release (v0.1.0).",
        ),
        "lua" to DesktopLibrary(
            cmakeFind = listOf("find_package(Lua 5.4 REQUIRED)"),
            cmakeLink = listOf("${'$'}{LUA_LIBRARIES}"),
            cmakeIncludes = listOf("${'$'}{LUA_INCLUDE_DIR}"),
            // Debian and Ubuntu call it lua5.5 or lua5.4, Fedora and Homebrew lua, FreeBSD lua-5.4.
            // NativeForge bundles Lua 5.5; the templates also build with 5.4.
            pkgConfig = listOf(
                "${'$'}(firstword ${'$'}(foreach m,lua5.5 lua-5.5 lua55 lua5.4 lua-5.4 lua54,${'$'}(if ${'$'}(shell pkg-config --exists ${'$'}(m) && echo y),${'$'}(m))) lua)",
            ),
        ),
        "sqlite3" to DesktopLibrary(
            cmakeFind = listOf("find_package(SQLite3 REQUIRED)"),
            cmakeLink = listOf("SQLite::SQLite3"),
            pkgConfig = listOf("sqlite3"),
        ),
        "ncursesw" to DesktopLibrary(
            cmakeFind = listOf("set(CURSES_NEED_NCURSES TRUE)", "set(CURSES_NEED_WIDE TRUE)", "find_package(Curses REQUIRED)"),
            cmakeLink = listOf("${'$'}{CURSES_LIBRARIES}"),
            cmakeIncludes = listOf("${'$'}{CURSES_INCLUDE_DIRS}"),
            pkgConfig = listOf("ncursesw"),
        ),
        // A tool, not a library: Meson's "cython" language finds it.
        "cython" to DesktopLibrary(note = "Cython: pip install cython (and meson); Meson finds it."),
        "glm" to DesktopLibrary(
            cmakeFind = listOf("find_package(glm REQUIRED CONFIG)"),
            cmakeLink = listOf("glm::glm"),
            pkgConfig = listOf("glm"),
        ),
        "nlohmann-json" to DesktopLibrary(
            cmakeFind = listOf("find_package(nlohmann_json 3 REQUIRED)"),
            cmakeLink = listOf("nlohmann_json::nlohmann_json"),
            pkgConfig = listOf("nlohmann_json"),
        ),
        "entt" to DesktopLibrary(
            cmakeFind = listOf("find_package(EnTT REQUIRED CONFIG)"),
            cmakeLink = listOf("EnTT::EnTT"),
            pkgConfig = listOf("entt"),
        ),
        "flecs" to DesktopLibrary(
            cmakeFind = listOf("find_package(flecs REQUIRED CONFIG)"),
            // flecs' own install exports both targets; vcpkg and others export only one of them.
            cmakeLink = listOf("${'$'}<IF:${'$'}<TARGET_EXISTS:flecs::flecs_static>,flecs::flecs_static,flecs::flecs>"),
            makeLibs = listOf("-lflecs", "-lpthread"),
            note = "flecs 4 (https://github.com/SanderMertens/flecs): your package manager's, or build its CMake project.",
        ),
        "imgui" to DesktopLibrary(
            cmakeFind = listOf("find_package(imgui CONFIG REQUIRED)"),
            cmakeLink = listOf("imgui::imgui"),
            defines = listOf("IMGUI_IMPL_OPENGL_ES3"),
            makeLibs = listOf("-limgui"),
            note = "Dear ImGui with its SDL3 and OpenGL ES 3 backends, e.g. vcpkg's imgui[sdl3-binding,opengl3-binding].",
        ),
        "mbedtls" to DesktopLibrary(
            cmakeFind = listOf("find_package(MbedTLS 3 REQUIRED CONFIG)"),
            cmakeLink = listOf("MbedTLS::mbedtls", "MbedTLS::mbedx509", "MbedTLS::mbedcrypto"),
            pkgConfig = listOf("mbedtls", "mbedx509", "mbedcrypto"),
            note = "Mbed TLS 3.6 (https://github.com/Mbed-TLS/mbedtls), a long-term support version.",
        ),
        "whisper" to DesktopLibrary(
            cmakeFind = listOf("find_package(whisper REQUIRED CONFIG)"),
            cmakeLink = listOf("whisper"),
            pkgConfig = listOf("whisper"),
            note = "whisper.cpp 1.9 (https://github.com/ggml-org/whisper.cpp): build and install its CMake project.",
        ),
        "miniaudio" to header("MINIAUDIO_INCLUDE_DIR", "miniaudio.h", "miniaudio is one header: install it or put miniaudio.h in include/.")
            .copy(cmakeFind = listOf(
                "find_path(MINIAUDIO_INCLUDE_DIR miniaudio.h HINTS ${'$'}{CMAKE_CURRENT_SOURCE_DIR}/include REQUIRED)",
                "find_package(Threads REQUIRED)",
            ), cmakeLink = listOf("Threads::Threads", "${'$'}{CMAKE_DL_LIBS}"), makeLibs = listOf("-lpthread")),
        "slint" to DesktopLibrary(
            cmakeFind = listOf("find_package(Slint REQUIRED)"),
            cmakeLink = listOf("Slint::Slint"),
            note = "Slint's C++ release (https://slint.dev/docs/cpp); slint_target_sources() compiles the .slint files.",
        ),
        "stb" to header("STB_INCLUDE_DIR", "stb_image.h", "stb is a set of headers: install them or put them in include/."),
    )

    /**
     * Packages whose API only exists on Android, with the NDK libraries the program links.
     * A desktop build stops with a clear message; a build with the NDK's own toolchain file
     * outside NativeForge still works.
     */
    val androidOnly: Map<String, List<String>> = mapOf(
        "native-app-glue" to listOf("android", "log"),
    )

    /** NDK libraries of bundled packages, for builds with the NDK outside NativeForge. */
    val ndkLibraries: Map<String, List<String>> = mapOf(
        "opengles" to listOf("EGL", "GLESv3"),
        "vulkan" to listOf("vulkan"),
    )

    /** Packages a desktop build cannot use yet, with the reason shown to the user. */
    val unsupported: Map<String, String> = mapOf(
        "lvgl" to "The LVGL examples use NativeForge's LVGL build (lv_conf.h and the lv_nativeforge glue), " +
            "which is not available outside NativeForge yet.",
        "android-bridge" to "android-bridge calls Android through NativeForge's program host: build this project in NativeForge.",
    )

    /** True when the program can only be built for Android. */
    fun isAndroidOnly(packages: List<String>): Boolean = packages.any { it in androidOnly }
}
