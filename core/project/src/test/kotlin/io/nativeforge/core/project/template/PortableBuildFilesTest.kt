package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** Generated CMakeLists.txt and Makefiles build in NativeForge and on desktop systems. */
class PortableBuildFilesTest {

    private fun generate(id: String, buildSystem: BuildSystemKind, language: Language = Language.CPP): String {
        val template = ProjectTemplates.byId(id)!!
        val files = template.generate("demo", ProjectOptions(language = language, buildSystem = buildSystem)).files
        return files.getValue(if (buildSystem == BuildSystemKind.CMAKE) "CMakeLists.txt" else "Makefile")
    }

    @Test
    fun `every template package is known to the desktop build`() {
        ProjectTemplates.all.flatMap { it.requiredPackages }.distinct().forEach { name ->
            val known = name in DesktopLibraries.byPackage || name in DesktopLibraries.androidOnly ||
                name in DesktopLibraries.unsupported
            assertTrue(known, "$name has no desktop mapping")
        }
    }

    @Test
    fun `graphical CMake projects are shared libraries in NativeForge and executables elsewhere`() {
        val cmake = generate("sdl3", BuildSystemKind.CMAKE)
        assertTrue("if(NATIVEFORGE OR ANDROID)\n    # On Android" in cmake)
        assertTrue("    add_library(main SHARED \${SOURCES})\nelse()\n    add_executable(main \${SOURCES})" in cmake)
        // NativeForge's own branch is unchanged.
        assertTrue("if(NATIVEFORGE)\n" in cmake)
        assertTrue("target_link_libraries(main PRIVATE \${NATIVEFORGE_LIBRARIES})\nelse()" in cmake)
        assertTrue("    find_package(SDL3 REQUIRED CONFIG)\n    target_link_libraries(main PRIVATE SDL3::SDL3)" in cmake)
        assertTrue(cmake.trimEnd().endsWith("endif()"))
    }

    @Test
    fun `desktop CMake finds every library of the template`() {
        val cmake = generate("raylib-physics", BuildSystemKind.CMAKE)
        assertTrue("find_package(raylib REQUIRED)" in cmake)
        assertTrue("find_package(box2d 3 QUIET)" in cmake && "GIT_TAG v3.2.0" in cmake)
        assertTrue("find_path(RAYGUI_INCLUDE_DIR raygui.h HINTS \${CMAKE_CURRENT_SOURCE_DIR}/include REQUIRED)" in cmake)
        assertTrue("target_link_libraries(main PRIVATE raylib box2d::box2d)" in cmake)
        assertTrue("target_include_directories(main PRIVATE \${RAYGUI_INCLUDE_DIR})" in cmake)

        val imgui = generate("imgui", BuildSystemKind.CMAKE)
        assertTrue("target_compile_definitions(main PRIVATE IMGUI_IMPL_OPENGL_ES3)" in imgui)
    }

    @Test
    fun `desktop builds find Allegro and its add-ons with pkg-config`() {
        val cmake = generate("allegro", BuildSystemKind.CMAKE, Language.C)
        assertTrue("    find_package(PkgConfig REQUIRED)\n" in cmake)
        assertTrue("pkg_check_modules(ALLEGRO REQUIRED IMPORTED_TARGET allegro-5 allegro_main-5 allegro_primitives-5" in cmake)
        assertTrue(Regex("target_link_libraries\\(main PRIVATE .*PkgConfig::ALLEGRO").containsMatchIn(cmake))

        val make = generate("allegro", BuildSystemKind.MAKE, Language.C)
        assertTrue("allegro_ttf-5" in make)
        assertTrue("allegro_acodec-5" in make)
    }

    @Test
    fun `console CMake projects stay executables everywhere`() {
        val cmake = generate("console", BuildSystemKind.CMAKE, Language.C)
        assertFalse("add_library" in cmake)
        assertFalse(" REQUIRED" in cmake)
        assertTrue("find_library(MATH_LIBRARY m)" in cmake)
    }

    @Test
    fun `android only templates build with the NDK and explain the desktop error`() {
        val cmake = generate("opengles", BuildSystemKind.CMAKE, Language.C)
        assertTrue("elseif(ANDROID)" in cmake)
        assertTrue("target_link_libraries(main PRIVATE native_app_glue android log EGL GLESv3 m)" in cmake)
        assertTrue("message(FATAL_ERROR \"This program uses android_native_app_glue" in cmake)
        assertFalse("add_executable" in cmake)

        val makefile = generate("vulkan", BuildSystemKind.MAKE, Language.C)
        assertTrue("ifdef NATIVEFORGE\nPROGRAM := build/make/libmain.so\nelse\n\$(error This program uses android_native_app_glue" in makefile)
    }

    @Test
    fun `templates without a desktop build say why`() {
        assertTrue("message(FATAL_ERROR \"The LVGL examples" in generate("lvgl", BuildSystemKind.CMAKE))
        assertTrue("\$(error The LVGL examples" in generate("lvgl", BuildSystemKind.MAKE))
    }

    @Test
    fun `Makefiles keep NativeForge's program and use pkg-config elsewhere`() {
        val makefile = generate("sdl3", BuildSystemKind.MAKE)
        assertTrue("ifdef NATIVEFORGE\nPROGRAM := build/make/libmain.so\nelse\n" in makefile)
        assertTrue("PROGRAM := \$(OUT)/main\$(EXE)" in makefile)
        assertTrue("PKGS := sdl3\n" in makefile)
        assertTrue("LDLIBS += \$(shell pkg-config --libs \$(PKGS))" in makefile)
        // No find(1): Windows has a different find.
        assertFalse("\$(shell find" in makefile)
        assertTrue("\t\$(CXX) \$(CXXFLAGS) \$(CPPFLAGS) -std=" in makefile)

        val console = generate("console", BuildSystemKind.MAKE, Language.C)
        assertTrue("ifdef NATIVEFORGE\nPROGRAM := build/make/main\nelse\n" in console)
        assertFalse("PKGS :=" in console)
        assertTrue("LDLIBS += -lm" in console)
        assertTrue("\t\$(CC) \$(OBJS) -o \$@ \$(LDFLAGS) \$(LDLIBS)" in console)
    }

    @Test
    fun `flecs is found with its CMake package or linked by name`() {
        val cmake = TemplateSources.cmakeLists(Language.CPP, "c++20", RuntimeKind.SDL3, listOf("sdl3", "flecs"))
        assertTrue("    find_package(flecs REQUIRED CONFIG)\n" in cmake)
        assertTrue("\$<IF:\$<TARGET_EXISTS:flecs::flecs_static>,flecs::flecs_static,flecs::flecs>" in cmake)
        val makefile = TemplateSources.makefile(Language.CPP, "c++20", RuntimeKind.CONSOLE, listOf("flecs"))
        assertTrue("LDLIBS += -lflecs -lpthread -lm" in makefile)
    }

    @Test
    fun `lua is found under its distribution specific pkg-config names`() {
        val makefile = generate("lua-console", BuildSystemKind.MAKE, Language.C)
        assertTrue("lua5.4 lua-5.4 lua54" in makefile)
        assertTrue("find_package(Lua 5.4 REQUIRED)" in generate("lua-console", BuildSystemKind.CMAKE, Language.C))
    }
}
