package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The Inode example: an expert file manager, in layers. */
class InodeTemplateTest {

    private fun generate(buildSystem: BuildSystemKind = BuildSystemKind.CMAKE) =
        ProjectTemplates.byId("sdl3-inode")!!.generate("demo", ProjectOptions(language = Language.CPP, buildSystem = buildSystem))

    @Test
    fun `the project has every file of the resource folder`() {
        val folder = File(checkNotNull(javaClass.getResource("/io/nativeforge/core/project/templates/sdl3-inode")).toURI())
        val written = folder.walkTopDown().filter { it.isFile }.map { it.relativeTo(folder).invariantSeparatorsPath }.toSet()
        assertEquals(written, generate().files.keys - ".gitignore")
    }

    @Test
    fun `it builds with CMake and its tests, or with the built-in build`() {
        val project = generate()
        assertEquals(BuildSystemKind.CMAKE, project.config.buildSystem)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals("c++20", project.config.standard)
        assertEquals(listOf("sdl3", "sdl3-image", "sdl3-ttf", "android-bridge"), project.config.packages)
        val cmake = project.files.getValue("CMakeLists.txt")
        assertTrue("project(demo LANGUAGES C CXX)" in cmake && "add_library(main SHARED src/main.cpp)" in cmake)
        assertTrue("add_test(NAME inode_tests" in cmake)

        val single = generate(BuildSystemKind.SINGLE)
        assertTrue("CMakeLists.txt" !in single.files)
        assertTrue("@PROJECT_NAME@" !in (project.files.values + single.files.values).joinToString("\n"))
        assertTrue("\"demo\"" in project.files.getValue("src/main.cpp"))
    }

    @Test
    fun `exported apps declare what a file manager needs`() {
        val permissions = generate().config.export.permissions
        listOf(AppPermission.STORAGE, AppPermission.ALL_FILES, AppPermission.INSTALL_PACKAGES, AppPermission.INSTALLED_APPS)
            .forEach { assertTrue(it.isIn(permissions), it.name) }
    }

    @Test
    fun `only the platform layer and main know SDL, and only one file knows Android`() {
        val sources = generate().files.filterKeys { it.startsWith("src/") }
        val sdlUsers = sources.filterValues { "#include <SDL3" in it }.keys
        assertTrue(sdlUsers.isNotEmpty())
        assertTrue(sdlUsers.all { it.startsWith("src/platform/") || it == "src/main.cpp" }, sdlUsers.toString())
        assertEquals(setOf("src/platform/android_phone.cpp"), sources.filterValues { "#include <nf/" in it || "<jni.h>" in it }.keys)
    }

    @Test
    fun `archives need no library and cannot write outside the destination`() {
        val files = generate().files
        val includes = files.filterKeys { it.startsWith("src/") }.values.flatMap(String::lines).filter { it.startsWith("#include") }
        assertTrue(includes.none { "zlib" in it })
        assertTrue("if (part == \"..\") return false;" in files.getValue("src/archive/archive.cpp"))
        files.filterKeys { it.startsWith("src/archive/") }.forEach { (path, text) -> assertTrue("symlink(" !in text, "$path must not create links") }
        // APKs are zips with a signing block.
        assertTrue("\"APK Sig Block 42\"" in files.getValue("src/archive/zip_reader.cpp"))
    }

    @Test
    fun `it is black with one amber accent`() {
        assertTrue("accent{255, 176, 0, 255}" in generate().files.getValue("src/ui/theme.h"))
    }
}
