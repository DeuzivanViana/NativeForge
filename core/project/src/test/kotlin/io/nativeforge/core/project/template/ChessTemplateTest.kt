package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The Nightfile example: chess against the CPU, in layers. */
class ChessTemplateTest {

    private fun generate(buildSystem: BuildSystemKind = BuildSystemKind.CMAKE) =
        ProjectTemplates.byId("sdl3-chess")!!.generate("demo", ProjectOptions(language = Language.CPP, buildSystem = buildSystem))

    @Test
    fun `the project has every file of the resource folder`() {
        val folder = File(checkNotNull(javaClass.getResource("/io/nativeforge/core/project/templates/sdl3-chess")).toURI())
        val written = folder.walkTopDown().filter { it.isFile }.map { it.relativeTo(folder).invariantSeparatorsPath }.toSet()
        assertEquals(written, generate().files.keys - ".gitignore")
    }

    @Test
    fun `it builds with CMake and its tests, or with the built-in build`() {
        val project = generate()
        assertEquals(BuildSystemKind.CMAKE, project.config.buildSystem)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals("c++20", project.config.standard)
        assertEquals(listOf("sdl3", "sdl3-image", "sdl3-ttf"), project.config.packages)
        val cmake = project.files.getValue("CMakeLists.txt")
        assertTrue("project(demo LANGUAGES C CXX)" in cmake && "add_library(main SHARED src/main.cpp)" in cmake)
        assertTrue("add_test(NAME nightfile_tests" in cmake)

        val single = generate(BuildSystemKind.SINGLE)
        assertTrue("CMakeLists.txt" !in single.files)
        assertTrue("@PROJECT_NAME@" !in (project.files.values + single.files.values).joinToString("\n"))
    }

    @Test
    fun `only the platform layer and main know SDL`() {
        val users = generate().files.filter { (path, text) -> path.startsWith("src/") && "SDL3" in text }.keys
        assertTrue(users.isNotEmpty())
        assertTrue(users.all { it.startsWith("src/platform/") || it == "src/main.cpp" }, users.toString())
    }
}
