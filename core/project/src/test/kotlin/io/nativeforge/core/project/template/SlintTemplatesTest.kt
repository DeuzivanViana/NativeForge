package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** The Slint templates: a .slint file compiled on the phone, C++ that runs it on SDL3. */
class SlintTemplatesTest {

    private fun generate(id: String, buildSystem: BuildSystemKind = BuildSystemKind.SINGLE, standard: String = "c++20") =
        ProjectTemplates.byId(id)!!.generate("demo", ProjectOptions(Language.CPP, standard, buildSystem))

    @Test
    fun `slint templates run in the SDL host with the slint package`() {
        listOf("slint", "slint-dashboard").forEach { id ->
            val project = generate(id)
            assertEquals(RuntimeKind.SDL3, project.config.runtime)
            assertEquals(listOf("sdl3", "slint"), project.config.packages)
            assertEquals(listOf(BuildSystemKind.SINGLE, BuildSystemKind.CMAKE), ProjectTemplates.byId(id)!!.buildSystems)
            val main = project.files.getValue("src/main.cpp")
            assertTrue("#include <slint_nativeforge.h>" in main && "slint_nativeforge::init()" in main, id)
        }
    }

    @Test
    fun `generated code needs C++20, so older standards are raised`() {
        assertEquals("c++20", generate("slint", standard = "c++17").config.standard)
        assertEquals("c++23", generate("slint", standard = "c++23").config.standard)
    }

    @Test
    fun `the dashboard includes the header the Slint compiler writes for its ui file`() {
        val files = generate("slint-dashboard").files
        assertTrue("export component Dashboard inherits Window" in files.getValue("src/dashboard.slint"))
        assertTrue("export global Stats" in files.getValue("src/dashboard.slint"))
        val main = files.getValue("src/main.cpp")
        assertTrue("#include \"dashboard.h\"" in main && "global<Stats>()" in main)
        val stats = files.getValue("src/device_stats.cpp")
        assertTrue("ACTION_BATTERY_CHANGED" in stats || "BATTERY_CHANGED" in stats)
        assertTrue("getCurrentThermalStatus" in stats && "/proc/meminfo" in stats)
    }

    @Test
    fun `cmake projects compile the slint file with slint_target_sources`() {
        val cmake = generate("slint-dashboard", BuildSystemKind.CMAKE).files.getValue("CMakeLists.txt")
        assertTrue("find_package(Slint REQUIRED)" in cmake)
        assertTrue("set(SOURCES src/main.cpp src/device_stats.cpp)" in cmake)
        assertTrue("slint_target_sources(main src/dashboard.slint EDITION 1.19)" in cmake)
        assertTrue("# src/dashboard.slint becomes dashboard.h" in cmake)
        assertTrue("add_library(main SHARED \${SOURCES})" in cmake)
        assertTrue("project(demo LANGUAGES C CXX)" in cmake)
        assertFalse("@" in cmake.replace("@PROJECT_NAME@", ""), "every placeholder is filled")
    }

    @Test
    fun `the app template names its window after the project`() {
        assertTrue("title: \"demo\";" in generate("slint").files.getValue("src/app.slint"))
    }
}
