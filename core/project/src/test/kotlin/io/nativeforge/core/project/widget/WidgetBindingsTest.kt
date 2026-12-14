package io.nativeforge.core.project.widget

import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull
import kotlin.test.assertTrue

class WidgetBindingsTest {
    private val dir: File = Files.createTempDirectory("nf-widgets").toFile()
    private val file = File(dir, "widgets.json")

    @Test
    fun `a binding survives a new instance`() {
        WidgetBindings(file).bind(7, "game")
        assertEquals("game", WidgetBindings(file).projectFor(7))
        assertNull(WidgetBindings(file).projectFor(8))
    }

    @Test
    fun `binding a widget again replaces its project`() {
        val bindings = WidgetBindings(file)
        bindings.bind(7, "game")
        bindings.bind(7, "/storage/emulated/0/Projects/tool")
        assertEquals("/storage/emulated/0/Projects/tool", bindings.projectFor(7))
        assertEquals(1, bindings.all().size)
    }

    @Test
    fun `removed and stale widgets are forgotten`() {
        val bindings = WidgetBindings(file)
        bindings.bind(1, "a")
        bindings.bind(2, "b")
        bindings.bind(3, "a")
        bindings.remove(listOf(2))
        assertNull(bindings.projectFor(2))
        bindings.retainOnly(setOf(3, 99))
        assertEquals(mapOf(3 to "a"), bindings.all())
    }

    @Test
    fun `widgets of a project are found by its key`() {
        val bindings = WidgetBindings(file)
        bindings.bind(1, "a")
        bindings.bind(2, "b")
        bindings.bind(3, "a")
        assertEquals(setOf(1, 3), bindings.widgetsOf("a"))
    }

    @Test
    fun `invalid ids and keys are refused`() {
        val bindings = WidgetBindings(file)
        assertFailsWith<IllegalArgumentException> { bindings.bind(0, "a") }
        assertFailsWith<IllegalArgumentException> { bindings.bind(-4, "a") }
        assertFailsWith<IllegalArgumentException> { bindings.bind(1, " ") }
        assertFailsWith<IllegalArgumentException> { bindings.bind(1, "a\u0000b") }
        assertFailsWith<IllegalArgumentException> { bindings.bind(1, "x".repeat(5000)) }
        assertTrue(bindings.all().isEmpty())
    }

    @Test
    fun `an unreadable file reads as no bindings and is replaced on the next write`() {
        file.writeText("{ not json")
        val bindings = WidgetBindings(file)
        assertTrue(bindings.all().isEmpty())
        bindings.bind(5, "game")
        assertEquals("game", WidgetBindings(file).projectFor(5))
    }

    @Test
    fun `writes are atomic and leave no temporary files`() {
        val bindings = WidgetBindings(file)
        (1..5).forEach { bindings.bind(it, "p$it") }
        assertTrue(dir.list()!!.all { it == "widgets.json" }, dir.list()!!.joinToString())
    }
}
