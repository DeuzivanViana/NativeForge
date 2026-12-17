package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind

/**
 * Source code of the built-in templates: the short console sources inline, the build scripts
 * (CMake, Make) generated from the project's libraries, and accessors for the larger samples,
 * which are plain files read with [TemplateResources]. `@PROJECT_NAME@` is replaced on generation.
 */
internal object TemplateSources {

    val CONSOLE_C = """
        |#include <stdio.h>
        |
        |int main(void) {
        |    char name[64];
        |
        |    printf("Hello from @PROJECT_NAME@!\n");
        |    printf("What is your name? ");
        |    fflush(stdout);
        |
        |    if (fgets(name, sizeof name, stdin) != NULL) {
        |        printf("Nice to meet you, %s", name);
        |    }
        |    return 0;
        |}
        |""".trimMargin()

    val CONSOLE_CPP = """
        |#include <iostream>
        |#include <string>
        |
        |int main() {
        |    std::cout << "Hello from @PROJECT_NAME@!\n";
        |    std::cout << "What is your name? " << std::flush;
        |
        |    std::string name;
        |    std::getline(std::cin, name);
        |    std::cout << "Nice to meet you, " << name << "!\n";
        |    return 0;
        |}
        |""".trimMargin()

    /**
     * CMakeLists.txt for a template: every source under src/, linked with the project's libraries.
     *
     * Inside NativeForge (`NATIVEFORGE` is set) it behaves as it always did. Everywhere else a
     * desktop branch builds an executable and finds the same [packages] with `find_package()`
     * ([DesktopLibraries]), so the project also builds on Linux, macOS and Windows unchanged.
     */
    fun cmakeLists(
        language: Language,
        standard: String,
        runtime: RuntimeKind,
        packages: List<String> = emptyList(),
    ): String = buildString {
        val cmakeLanguage = if (language == Language.C) "C" else "CXX"
        val version = standard.filter(Char::isDigit)
        val androidOnly = DesktopLibraries.isAndroidOnly(packages)
        appendLine("# 3.22 or newer; policies up to CMake 4.2 use their new behaviour.")
        appendLine("cmake_minimum_required(VERSION 3.22...4.2)")
        appendLine("project(@PROJECT_NAME@ LANGUAGES C CXX)")
        appendLine()
        appendLine("set(CMAKE_${cmakeLanguage}_STANDARD $version)")
        appendLine("set(CMAKE_${cmakeLanguage}_STANDARD_REQUIRED ON)")
        appendLine("set(CMAKE_EXPORT_COMPILE_COMMANDS ON)")
        appendLine()
        appendLine("file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.c src/*.cpp src/*.cc)")
        appendLine()
        if (androidOnly) {
            appendLine("# Android only (android_native_app_glue). Builds in NativeForge, or with the Android NDK:")
            appendLine("#   cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=<ndk>/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a")
        } else {
            appendLine("# Builds in NativeForge and on desktop Linux, macOS and Windows:")
            appendLine("#   cmake -S . -B build && cmake --build build")
            appendLine("# NativeForge sets NATIVEFORGE=ON; everywhere else the desktop branches below are used.")
        }
        appendLine()
        appendLine("# NativeForge runs the target named \"main\" (Build settings › CMake target).")
        when {
            !runtime.producesSharedLibrary -> appendLine("add_executable(main ${'$'}{SOURCES})")
            androidOnly -> {
                appendLine("# Graphical programs are shared libraries loaded by NativeForge's activity.")
                appendLine("add_library(main SHARED ${'$'}{SOURCES})")
            }
            else -> {
                appendLine("if(NATIVEFORGE OR ANDROID)")
                appendLine("    # On Android, graphical programs are shared libraries loaded by an activity.")
                appendLine("    add_library(main SHARED ${'$'}{SOURCES})")
                appendLine("else()")
                appendLine("    add_executable(main ${'$'}{SOURCES})")
                appendLine("endif()")
            }
        }
        appendLine("target_include_directories(main PRIVATE src include)")
        appendLine()
        appendLine("if(NATIVEFORGE)")
        appendLine("    # Libraries added in More › Libraries are linked automatically;")
        appendLine("    # NATIVEFORGE_LIBRARIES lists them if a target needs them explicitly.")
        appendLine("    target_link_libraries(main PRIVATE ${'$'}{NATIVEFORGE_LIBRARIES})")
        if (androidOnly) appendNdkBranch(packages) else appendDesktopCMake(packages)
        appendLine("endif()")
    }

    /**
     * A meson.build for a template: Meson has no file globbing, so it lists [sources] (paths
     * relative to the project). NativeForge passes the Android compiler, flags and libraries
     * through its native file, which also sets the `nativeforge` property; elsewhere the
     * graphical branch finds the libraries with `dependency()` (pkg-config).
     */
    fun mesonBuild(
        language: Language,
        standard: String,
        runtime: RuntimeKind,
        packages: List<String>,
        sources: List<String>,
        hasIncludeDir: Boolean = false,
    ): String = buildString {
        val androidOnly = DesktopLibraries.isAndroidOnly(packages)
        val languages = if (language == Language.C) "'c'" else "'c', 'cpp'"
        val standardOption = if (language == Language.C) "c_std=$standard" else "cpp_std=$standard"
        appendLine("project(${mesonString("@PROJECT_NAME@")}, $languages,")
        appendLine("  version: '0.1.0',")
        appendLine("  default_options: [${mesonString(standardOption)}, 'warning_level=2'])")
        appendLine()
        if (androidOnly) {
            appendLine("# Android only (android_native_app_glue): build it in NativeForge.")
        } else {
            appendLine("# Builds in NativeForge and on desktop systems:")
            appendLine("#   meson setup build && meson compile -C build")
        }
        appendLine("# Meson does not search for sources: add new files to this list.")
        appendLine("sources = files(")
        sources.sorted().forEach { appendLine("  ${mesonString(it)},") }
        appendLine(")")
        val includes = listOf("src") + (if (hasIncludeDir) listOf("include") else emptyList())
        appendLine("inc = include_directories(${includes.joinToString(", ") { mesonString(it) }})")
        appendLine()
        appendLine("# NativeForge runs the program of this target and links the libraries from")
        appendLine("# More › Libraries itself (see Build settings).")
        if (runtime.producesSharedLibrary) {
            appendLine("nativeforge = meson.get_external_property('nativeforge', false)")
            appendLine("# Link arguments for this program only, such as its Android entry point.")
            appendLine("entry = meson.get_external_property('nativeforge_entry_link_args', [])")
        }
        when {
            !runtime.producesSharedLibrary -> appendLine("executable('main', sources, include_directories: inc)")
            androidOnly -> {
                appendLine("if not nativeforge")
                appendLine("  error('This program uses android_native_app_glue (android_main), which only exists on Android. Build it in NativeForge.')")
                appendLine("endif")
                appendLine("# Graphical programs are shared libraries loaded by NativeForge's activity.")
                appendLine("shared_library('main', sources, include_directories: inc, link_args: entry)")
            }
            else -> {
                appendLine("if nativeforge")
                appendLine("  # On Android, graphical programs are shared libraries loaded by an activity.")
                appendLine("  shared_library('main', sources, include_directories: inc, link_args: entry)")
                appendLine("else")
                packages.mapNotNull { DesktopLibraries.unsupported[it] }.forEach { appendLine("  error(${mesonString(it)})") }
                val modules = packages.flatMap { DesktopLibraries.byPackage[it]?.pkgConfig.orEmpty() }
                    .filter { MESON_NAME.matches(it) }.distinct()
                val dependencies = modules.joinToString(", ") { "dependency(${mesonString(it)})" }
                appendLine("  executable('main', sources, include_directories: inc, dependencies: [$dependencies])")
                appendLine("endif")
            }
        }
    }

    /** pkg-config names written as `dependency()`; Make expressions (`$(...)`) are left out. */
    private val MESON_NAME = Regex("[A-Za-z0-9_.+-]+")

    /** [text] as a Meson string literal. */
    fun mesonString(text: String): String = "'" + text.replace("\\", "\\\\").replace("'", "\\'") + "'"

    /** `elseif(ANDROID)` for NDK builds outside NativeForge, and a clear error on desktop. */
    private fun StringBuilder.appendNdkBranch(packages: List<String>) {
        val ndkLibraries = packages.flatMap { DesktopLibraries.androidOnly[it] ?: DesktopLibraries.ndkLibraries[it].orEmpty() }
        appendLine("elseif(ANDROID)")
        appendLine("    # Outside NativeForge, with the NDK's toolchain file: the glue comes from the NDK.")
        appendLine("    set(GLUE_DIR ${'$'}{ANDROID_NDK}/sources/android/native_app_glue)")
        appendLine("    add_library(native_app_glue STATIC ${'$'}{GLUE_DIR}/android_native_app_glue.c)")
        appendLine("    target_include_directories(native_app_glue PUBLIC ${'$'}{GLUE_DIR})")
        appendLine("    # Keep the entry point exported although it comes from a static library.")
        appendLine("    target_link_options(main PRIVATE -Wl,-u,ANativeActivity_onCreate)")
        appendLine("    target_link_libraries(main PRIVATE " + (listOf("native_app_glue") + ndkLibraries + "m").distinct().joinToString(" ") + ")")
        appendLine("else()")
        appendLine("    message(FATAL_ERROR \"This program uses android_native_app_glue (android_main), which only exists on Android. \"")
        appendLine("        \"Build it in NativeForge, or with the Android NDK's toolchain file.\")")
    }

    /** The `else()` branch: the same libraries found on a desktop system. */
    private fun StringBuilder.appendDesktopCMake(packages: List<String>) {
        appendLine("else()")
        appendLine("    # Desktop: the same libraries from your package manager (apt, dnf, pacman, Homebrew,")
        appendLine("    # MSYS2, vcpkg...). If one is not found, pass -DCMAKE_PREFIX_PATH=<its install folder>.")
        appendLine("    # Libraries added later in More › Libraries need their find_package() here too.")
        val links = mutableListOf<String>()
        val includes = mutableListOf<String>()
        val defines = mutableListOf<String>()
        packages.forEach { name ->
            DesktopLibraries.unsupported[name]?.let { reason ->
                appendLine("    message(FATAL_ERROR \"$reason\")")
                return@forEach
            }
            val library = DesktopLibraries.byPackage[name]
            if (library == null) {
                appendLine("    # $name: find it here and add it to target_link_libraries() below.")
                return@forEach
            }
            library.note?.let { appendLine("    # $it") }
            library.cmakeFind.forEach { appendLine("    $it") }
            links += library.cmakeLink
            includes += library.cmakeIncludes
            defines += library.defines
        }
        if (links.isNotEmpty()) appendLine("    target_link_libraries(main PRIVATE ${links.distinct().joinToString(" ")})")
        if (includes.isNotEmpty()) appendLine("    target_include_directories(main PRIVATE ${includes.distinct().joinToString(" ")})")
        if (defines.isNotEmpty()) appendLine("    target_compile_definitions(main PRIVATE ${defines.distinct().joinToString(" ")})")
        appendLine("    # libm is separate from libc on Linux and the BSDs.")
        appendLine("    find_library(MATH_LIBRARY m)")
        appendLine("    if(MATH_LIBRARY)")
        appendLine("        target_link_libraries(main PRIVATE ${'$'}{MATH_LIBRARY})")
        appendLine("    endif()")
    }

    /** Output folder and program of [makefile] inside NativeForge. */
    fun makeArtifact(runtime: RuntimeKind): String =
        if (runtime.producesSharedLibrary) "build/make/libmain.so" else "build/make/main"

    /**
     * GNU Makefile for a template. In NativeForge, CC, CXX, CFLAGS, CXXFLAGS, LDFLAGS and LDLIBS
     * come from the build; elsewhere a desktop block finds [packages] with pkg-config.
     */
    fun makefile(
        language: Language,
        standard: String,
        runtime: RuntimeKind,
        packages: List<String> = emptyList(),
    ): String = buildString {
        val cStandard = if (language == Language.C) standard else Language.C.defaultStandard
        val cxxStandard = if (language == Language.CPP) standard else Language.CPP.defaultStandard
        val linker = if (language == Language.C) "${'$'}(CC)" else "${'$'}(CXX)"
        val androidOnly = DesktopLibraries.isAndroidOnly(packages)
        appendLine("# Built with GNU Make. NativeForge passes CC, CXX, CFLAGS, CXXFLAGS, LDFLAGS and LDLIBS")
        appendLine("# with the Android toolchain and the libraries from More › Libraries.")
        if (androidOnly) {
            appendLine("# Android only: this program uses android_native_app_glue (android_main).")
        } else {
            appendLine("# Elsewhere (Linux, macOS, or Windows with MSYS2) just run make: the desktop block")
            appendLine("# below finds the same libraries with pkg-config.")
        }
        appendLine("OUT := build/make")
        appendLine("EXE := ${'$'}(if ${'$'}(filter Windows_NT,${'$'}(OS)),.exe)")
        appendLine("# Every .c, .cpp and .cc under src/, found by Make itself (no find, so it also works on Windows).")
        appendLine("rwildcard = ${'$'}(foreach d,${'$'}(wildcard ${'$'}(1:=/*)),${'$'}(call rwildcard,${'$'}d,${'$'}2) ${'$'}(filter ${'$'}(subst *,%,${'$'}2),${'$'}d))")
        appendLine("SRCS := ${'$'}(call rwildcard,src,*.c *.cpp *.cc)")
        appendLine("OBJS := ${'$'}(patsubst %,${'$'}(OUT)/obj/%.o,${'$'}(SRCS))")
        appendLine()
        appendLine("ifdef NATIVEFORGE")
        appendLine("PROGRAM := ${makeArtifact(runtime)}")
        appendLine("else")
        if (androidOnly) {
            appendLine("${'$'}(error This program uses android_native_app_glue (android_main), which only exists on Android. Build it in NativeForge)")
        } else {
            appendDesktopMake(packages)
        }
        appendLine("endif")
        appendLine()
        appendLine("all: ${'$'}(PROGRAM)")
        appendLine()
        appendLine("${'$'}(PROGRAM): ${'$'}(OBJS)")
        appendLine("\t$linker ${'$'}(OBJS) -o ${'$'}@ ${'$'}(LDFLAGS) ${'$'}(LDLIBS)")
        listOf("c" to "${'$'}(CC) ${'$'}(CFLAGS) ${'$'}(CPPFLAGS) -std=$cStandard",
            "cpp" to "${'$'}(CXX) ${'$'}(CXXFLAGS) ${'$'}(CPPFLAGS) -std=$cxxStandard",
            "cc" to "${'$'}(CXX) ${'$'}(CXXFLAGS) ${'$'}(CPPFLAGS) -std=$cxxStandard",
        ).forEach { (extension, compile) ->
            appendLine()
            appendLine("${'$'}(OUT)/obj/%.$extension.o: %.$extension")
            appendLine("\t@mkdir -p ${'$'}(dir ${'$'}@)")
            appendLine("\t$compile -MMD -MP -c ${'$'}< -o ${'$'}@")
        }
        appendLine()
        appendLine("clean:")
        appendLine("\trm -rf ${'$'}(OUT)")
        appendLine()
        appendLine("-include ${'$'}(OBJS:.o=.d)")
        appendLine(".PHONY: all clean")
    }

    /** Desktop half of [makefile]: the program name, default flags and pkg-config. */
    private fun StringBuilder.appendDesktopMake(packages: List<String>) {
        appendLine("# Desktop: libraries from your package manager (apt, dnf, pacman, Homebrew, MSYS2).")
        appendLine("# Libraries added later in More › Libraries need their pkg-config name in PKGS too.")
        appendLine("PROGRAM := ${'$'}(OUT)/main${'$'}(EXE)")
        appendLine("CFLAGS ?= -O2 -g")
        appendLine("CXXFLAGS ?= -O2 -g")
        appendLine("CPPFLAGS += -Isrc -Iinclude")
        appendLine("# MinGW has gcc but no cc.")
        appendLine("ifeq (${'$'}(EXE)${'$'}(origin CC),.exedefault)")
        appendLine("CC := gcc")
        appendLine("endif")
        val modules = mutableListOf<String>()
        val libs = mutableListOf<String>()
        val defines = mutableListOf<String>()
        packages.forEach { name ->
            DesktopLibraries.unsupported[name]?.let { reason ->
                appendLine("${'$'}(error ${reason.replace(",", "")})")
                return@forEach
            }
            val library = DesktopLibraries.byPackage[name]
            if (library == null) {
                appendLine("# $name: add its flags to CPPFLAGS and LDLIBS.")
                return@forEach
            }
            modules += library.pkgConfig
            libs += library.makeLibs
            defines += library.defines
        }
        if (modules.isNotEmpty()) {
            appendLine("PKGS := ${modules.distinct().joinToString(" ")}")
            appendLine("CPPFLAGS += ${'$'}(shell pkg-config --cflags ${'$'}(PKGS))")
            appendLine("LDLIBS += ${'$'}(shell pkg-config --libs ${'$'}(PKGS))")
        }
        if (defines.isNotEmpty()) appendLine("CPPFLAGS += " + defines.distinct().joinToString(" ") { "-D$it" })
        appendLine("LDLIBS += " + (libs.distinct() + "-lm").joinToString(" "))
    }

    val SDL3: String get() = TemplateResources.read("sdl3/main.cpp")

    val SDL3_C: String get() = TemplateResources.read("sdl3/main.c")

    val SFML: String get() = TemplateResources.read("sfml/main.cpp")

    val OPENGL_ES: String get() = TemplateResources.read("opengles/main.c")

    /** The OpenGL ES sample compiled as C++: only the entry point needs C linkage. */
    val OPENGL_ES_CPP: String get() = OPENGL_ES
        .replace("#include <math.h>", "#include <cmath>")
        .replace("void android_main(struct android_app* app) {", "extern \"C\" void android_main(struct android_app* app) {")

    val SDL2_CPP: String get() = TemplateResources.read("sdl2/main.cpp")

    val SDL2_C: String get() = TemplateResources.read("sdl2/main.c")

    val IMGUI: String get() = TemplateResources.read("imgui/main.cpp")

    val VULKAN: String get() = TemplateResources.read("vulkan/main.c")

    /** The Vulkan sample compiled as C++: Vulkan's headers are C++-ready, only the entry point needs C linkage. */
    val VULKAN_CPP: String get() = VULKAN
        .replace("#include <math.h>", "#include <cmath>")
        .replace("#include <string.h>", "#include <cstring>")
        .replace("#include <time.h>", "#include <ctime>")
        .replace("void android_main(struct android_app* app) {", "extern \"C\" void android_main(struct android_app* app) {")

    val VULKAN_VERTEX_SHADER: String get() = TemplateResources.read("vulkan/triangle.vert")

    val VULKAN_FRAGMENT_SHADER: String get() = TemplateResources.read("vulkan/triangle.frag")
}
