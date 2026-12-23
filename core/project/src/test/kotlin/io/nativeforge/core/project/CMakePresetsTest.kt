package io.nativeforge.core.project

import java.io.File
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class CMakePresetsTest {

    private val root: File = Files.createTempDirectory("nf-presets").toFile()

    @AfterTest
    fun cleanUp() {
        root.deleteRecursively()
    }

    private fun write(path: String, text: String) = File(root, path).apply { parentFile.mkdirs() }.writeText(text)

    private fun read(host: String = "Android") = assertNotNull(CMakePresets.read(root, host))

    @Test
    fun `a project without presets has none`() {
        assertNull(CMakePresets.read(root))
        assertEquals("", ProjectDetector.detect(root.also { write("CMakeLists.txt", "project(x)") }, "x").cmakePreset)
    }

    @Test
    fun `presets inherit variables and hidden ones are not offered`() {
        write(CMakePresets.FILE_NAME, TEMPLATE)
        val presets = read()
        assertEquals(listOf("debug", "release", "test", "asan"), presets.configurePresets.map { it.name })
        val asan = presets.find("asan")!!
        assertEquals("Tests + sanitizers", asan.displayName)
        assertEquals("Debug", asan.buildType)
        assertEquals(setOf("CMAKE_EXPORT_COMPILE_COMMANDS", "CMAKE_BUILD_TYPE", "BUILD_TESTS", "SANITIZE"), asan.variables)
        assertNull(asan.generator)
        assertEquals("", asan.description, "a description is not inherited")
    }

    @Test
    fun `detection picks a debug and a release preset, and tests use the one of a test preset`() {
        write("CMakeLists.txt", "project(app)")
        write(CMakePresets.FILE_NAME, TEMPLATE)
        val config = ProjectDetector.detect(root, "app")
        assertEquals("debug", config.cmakePreset)
        assertEquals("release", config.cmakeReleasePreset)
        val presets = read()
        assertEquals("test", presets.forTests("debug"))
        assertEquals("asan", presets.forTests("asan"))
    }

    @Test
    fun `presets for other systems are left out`() {
        write(
            CMakePresets.FILE_NAME,
            """{"version": 3, "configurePresets": [
              {"name": "win-base", "hidden": true, "condition": {"type": "equals", "lhs": "${'$'}{hostSystemName}", "rhs": "Windows"}},
              {"name": "msvc", "inherits": ["win-base"], "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug"}},
              {"name": "linux", "condition": {"type": "inList", "string": "${'$'}{hostSystemName}", "list": ["Linux", "Darwin"]}},
              {"name": "not-windows", "condition": {"type": "not", "condition": {"type": "matches", "string": "${'$'}{hostSystemName}", "regex": "^Win"}}},
              {"name": "phone", "condition": {"type": "equals", "lhs": "${'$'}env{NATIVEFORGE}", "rhs": "1"}},
              {"name": "unknown", "condition": {"type": "equals", "lhs": "${'$'}env{HOME}", "rhs": "x"}},
              {"name": "off", "condition": false}
            ]}""",
        )
        assertEquals(listOf("not-windows", "phone", "unknown"), read().configurePresets.map { it.name })
        assertEquals(listOf("linux", "not-windows", "phone", "unknown"), read("Linux").configurePresets.map { it.name })
    }

    @Test
    fun `the user's presets and included files count, and cycles end`() {
        write(CMakePresets.FILE_NAME, """{"version": 4, "include": ["cmake/base.json"], "configurePresets": [{"name": "dev", "inherits": "base"}]}""")
        write("cmake/base.json", """{"version": 4, "include": ["../CMakePresets.json"], "configurePresets": [
            {"name": "base", "hidden": true, "inherits": "base", "generator": "Unix Makefiles",
             "cacheVariables": {"CMAKE_BUILD_TYPE": {"type": "STRING", "value": "RelWithDebInfo"}, "GONE": null, "FLAG": true}}]}""")
        write(CMakePresets.USER_FILE_NAME, """{"version": 4, "configurePresets": [{"name": "Debug", "inherits": "dev", "cacheVariables": {"CMAKE_BUILD_TYPE": "${'$'}{presetName}"}}]}""")
        val presets = read()
        assertEquals(listOf("dev", "Debug"), presets.configurePresets.map { it.name })
        val dev = presets.find("dev")!!
        assertEquals("Unix Makefiles", dev.generator)
        assertEquals(setOf("CMAKE_BUILD_TYPE", "FLAG"), dev.variables)
        assertEquals("Debug", presets.defaultDebug()!!.name)
        assertEquals("dev", presets.defaultRelease()!!.name)
        assertEquals("dev", presets.forTests("dev"), "no test presets: the chosen one")
    }

    @Test
    fun `a broken file offers nothing and a preset with a toolchain file is not a default`() {
        write(CMakePresets.FILE_NAME, "{ not json")
        assertTrue(read().configurePresets.isEmpty())
        assertNull(read().defaultDebug())
        write(CMakePresets.FILE_NAME, """{"configurePresets": [
            {"name": "vcpkg", "toolchainFile": "${'$'}env{VCPKG_ROOT}/x.cmake", "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug"}},
            {"name": "plain", "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug"}}]}""")
        assertEquals("plain", read().defaultDebug()!!.name)
        write(CMakePresets.FILE_NAME, """{"configurePresets": [{"name": "vcpkg", "toolchainFile": "x.cmake"}]}""")
        assertNull(read().defaultDebug())
        assertTrue(read().find("vcpkg")!!.hasToolchainFile)
    }

    private companion object {
        /** The presets of github.com/DeuzivanViana/Cpp-Template. */
        val TEMPLATE = """
            {"version": 3, "cmakeMinimumRequired": {"major": 3, "minor": 21, "patch": 0},
             "configurePresets": [
              {"name": "base", "hidden": true, "binaryDir": "${'$'}{sourceDir}/build/${'$'}{presetName}", "cacheVariables": {"CMAKE_EXPORT_COMPILE_COMMANDS": "ON"}},
              {"name": "debug", "displayName": "Debug", "inherits": "base", "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug", "BUILD_TESTS": "OFF"}},
              {"name": "release", "displayName": "Release", "inherits": "base", "cacheVariables": {"CMAKE_BUILD_TYPE": "Release", "BUILD_TESTS": "OFF"}},
              {"name": "test", "displayName": "Tests", "description": "Debug build and the tests", "inherits": "base", "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug", "BUILD_TESTS": "ON"}},
              {"name": "asan", "displayName": "Tests + sanitizers", "inherits": "test", "cacheVariables": {"SANITIZE": "ON"}}],
             "buildPresets": [{"name": "debug", "configurePreset": "debug"}],
             "testPresets": [{"name": "test", "configurePreset": "test"}, {"name": "asan", "configurePreset": "asan"}]}
        """.trimIndent()
    }
}
