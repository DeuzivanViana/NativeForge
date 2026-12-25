package io.nativeforge.core.usecases

import io.nativeforge.core.export.license.LicenseCatalog
import io.nativeforge.core.packages.install.PackageLicense
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class ExportLicensesTest {
    private val legal = File("../../app/src/main/assets/legal")
    private val catalog = LicenseCatalog.parse(File(legal, "components.json").readText()) { File(legal, "texts/$it").readText() }
    private val packages = FakePackages(
        installed = setOf("box2d", "slint", "readline", "zstd"),
        licenses = listOf(
            PackageLicense("readline", "8.3", emptyMap(), listOf("GPL-3.0")),
            PackageLicense("zstd", "1.5", mapOf("LICENSE" to "BSD License\nfor Zstandard"), emptyList()),
        ),
    )
    private val licenses = ExportLicenses({ catalog }, packages)

    private fun project(vararg names: String) = Project(File("/projects/game"), ProjectConfig(name = "game", packages = names.toList()))

    @Test
    fun `an app's notices have its libraries and the runtime, not other libraries`() {
        val text = licenses.forApp(project("box2d", "readline", "zstd"), "My Game")
        assertTrue(text.startsWith("My Game contains"))
        assertTrue("Erin Catto" in text)
        assertTrue("* readline 8.3\n  License: GPL-3.0" in text)
        assertTrue("for Zstandard" in text)
        assertTrue("NativeForge runtime" in text)
        assertFalse("* LVGL" in text)
        assertFalse("* Sora Editor" in text, "the IDE's own libraries are not in an exported app")
    }

    @Test
    fun `a page with Python names CPython and the web C library`() {
        val text = licenses.forWeb(listOf("python-wasi"), "Page")
        assertTrue("* CPython for WebAssembly" in text)
        assertTrue("* wasi-libc" in text)
        assertFalse("Termux terminal-view" in text)
    }

    @Test
    fun `packages whose license reaches the whole app are found`() {
        assertEquals(listOf("slint", "readline"), licenses.copyleftPackages(project("box2d", "readline", "slint", "zstd")))
        assertEquals(emptyList(), licenses.copyleftPackages(project("box2d", "zstd")))
    }
}
