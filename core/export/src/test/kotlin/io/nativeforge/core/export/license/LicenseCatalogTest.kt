package io.nativeforge.core.export.license

import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class LicenseCatalogTest {
    /** The list the app ships, read from the sources. */
    private val legal = File("../../app/src/main/assets/legal")
    private val catalog = LicenseCatalog.parse(File(legal, "components.json").readText()) { File(legal, "texts/$it").readText() }

    @Test
    fun `every component of the app's list has readable license texts`() {
        assertTrue(catalog.components.size > 50)
        catalog.components.filter { it.license != "Per package" }.forEach { component ->
            assertTrue(component.texts.isNotEmpty(), component.name)
            component.texts.forEach { assertTrue(catalog.text(it).isNotBlank(), "${component.name}: $it") }
        }
    }

    @Test
    fun `an exported app's runtime parts are listed, and a page's are others`() {
        val app = catalog.runtimeNotices(ExportKind.APP).map { it.name }
        assertTrue("NativeForge runtime" in app)
        assertTrue("Termux terminal-view and terminal-emulator" in app)
        assertFalse("wasi-libc" in app)
        assertTrue("wasi-libc" in catalog.runtimeNotices(ExportKind.WEB).map { it.name })
    }

    @Test
    fun `only Slint among the bundled libraries sets terms for the whole program`() {
        assertEquals(listOf("slint"), catalog.components.filter { it.copyleft }.map { it.packageName })
        assertNotNull(catalog.library("box2d"))
        assertNull(catalog.library("readline"))
    }

    @Test
    fun `notices list each library and write a shared text once`() {
        val mit = LicenseText("LICENSE", "Shared text\n")
        val text = LicenseNotices.write(
            "Game",
            listOf(
                LicenseNotice("One", "1.0", "MIT", "https://one.example", listOf(mit)),
                LicenseNotice("Two", null, null, null, listOf(mit.copy(content = "Shared text"), LicenseText("NOTICE", "Second"))),
                LicenseNotice("Three", "", null, null, emptyList()),
            ),
        )
        assertTrue("* One 1.0\n  License: MIT\n  https://one.example\n* Two\n* Three\n  The package has no license file" in text, text)
        assertEquals(1, Regex("Shared text").findAll(text).count())
        assertTrue("One, Two\n" in text)
        assertTrue("Second" in text)
    }
}
