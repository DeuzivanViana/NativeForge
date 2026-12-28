package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The Vigil example: a security camera of a phone, with an optional ESP32. */
class VigilTemplateTest {

    private val project =
        ProjectTemplates.byId("sdl3-vigil")!!.generate("demo", ProjectOptions(language = Language.CPP, buildSystem = BuildSystemKind.CMAKE))

    @Test
    fun `the project has every file of the resource folder`() {
        val folder = File(checkNotNull(javaClass.getResource("/io/nativeforge/core/project/templates/sdl3-vigil")).toURI())
        val written = folder.walkTopDown().filter { it.isFile }.map { it.relativeTo(folder).invariantSeparatorsPath }.toSet()
        assertEquals(written, project.files.keys - ".gitignore")
    }

    @Test
    fun `it builds with CMake, its tests and its web page`() {
        assertEquals(BuildSystemKind.CMAKE, project.config.buildSystem)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals("c++20", project.config.standard)
        assertEquals(listOf("sdl3", "sdl3-ttf", "stb", "mbedtls", "android-bridge"), project.config.packages)
        val cmake = project.files.getValue("CMakeLists.txt")
        assertTrue("project(demo LANGUAGES C CXX)" in cmake && "add_library(main SHARED src/main.cpp)" in cmake)
        assertTrue("add_test(NAME vigil_tests" in cmake && "embed_web.cmake" in cmake)
        assertTrue(project.files.values.none { "@PROJECT_NAME@" in it })
    }

    @Test
    fun `exported apps declare the camera, the network and the screen lock`() {
        val permissions = project.config.export.permissions
        listOf(AppPermission.CAMERA, AppPermission.INTERNET, AppPermission.BIOMETRIC).forEach { assertTrue(it.isIn(permissions), it.name) }
    }

    @Test
    fun `the detector and the protocol run on both sides, so they know neither Android nor Arduino`() {
        val shared = project.files.filterKeys { "/src/shared/" in it }
        assertTrue(shared.isNotEmpty())
        shared.forEach { (path, text) -> assertTrue(listOf("Arduino.h", "<SDL3", "<nf/", "<android/", "WiFi.h").none { it in text }, path) }
        assertTrue("firmware/vigil_esp32/src/shared" in project.files.getValue("CMakeLists.txt"))
    }

    @Test
    fun `only the platform layer and main know SDL and Android`() {
        val users = project.files.filterKeys { it.startsWith("src/") }.filterValues { "#include <SDL3" in it || "#include <nf/" in it || "#include <camera/" in it }.keys
        assertTrue(users.isNotEmpty() && users.all { it.startsWith("src/platform/") || it == "src/main.cpp" }, users.toString())
    }

    @Test
    fun `the web page loads nothing from outside and is not built from text`() {
        val web = project.files.filterKeys { it.startsWith("web/") }
        web.forEach { (path, text) -> assertTrue("innerHTML" !in text && "https://" !in text && "eval(" !in text, path) }
        assertTrue("default-src 'none'" in project.files.getValue("src/panel/request_guard.cpp"))
    }

    @Test
    fun `no key or network name is in the sources`() {
        val firmware = project.files.filterKeys { it.startsWith("firmware/") }.values.joinToString("\n")
        assertTrue("WiFi.begin(\"" !in firmware)
        assertTrue(project.files.values.none { "BEGIN PRIVATE KEY" in it || "BEGIN EC PRIVATE KEY" in it })
    }
}
