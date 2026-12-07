package io.nativeforge.feature.terminal

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class TerminalSessionListTest {
    private fun names(list: TerminalSessionList<String>) = list.all.map { it.displayName { n -> "Shell $n" } }

    @Test
    fun `a new session is added at the end and selected`() {
        val list = TerminalSessionList<String>()
        val first = list.add("a")
        val second = list.add("b")

        assertEquals(listOf("Shell 1", "Shell 2"), names(list))
        assertEquals(second.id, list.selectedId)
        assertEquals("b", list.selected?.session)
        assertTrue(list.select(first.id))
        assertEquals("a", list.selected?.session)
    }

    @Test
    fun `numbers of closed sessions are reused, ids are not`() {
        val list = TerminalSessionList<String>()
        val first = list.add("a")
        list.add("b")
        list.remove(first.id)
        val third = list.add("c")

        assertEquals(1, third.number)
        assertTrue(third.id > first.id)
        assertEquals(listOf("Shell 2", "Shell 1"), names(list))
    }

    @Test
    fun `closing the selected session selects its right neighbour, or the left one at the end`() {
        val list = TerminalSessionList<String>()
        val a = list.add("a")
        val b = list.add("b")
        val c = list.add("c")

        list.select(b.id)
        assertEquals("b", list.remove(b.id)?.session)
        assertEquals(c.id, list.selectedId)

        list.remove(c.id)
        assertEquals(a.id, list.selectedId)

        list.remove(a.id)
        assertNull(list.selectedId)
        assertTrue(list.isEmpty)
    }

    @Test
    fun `closing another session keeps the selection`() {
        val list = TerminalSessionList<String>()
        val a = list.add("a")
        val b = list.add("b")

        list.remove(a.id)
        assertEquals(b.id, list.selectedId)
    }

    @Test
    fun `renaming trims and cuts the name, and a blank name restores the default`() {
        val list = TerminalSessionList<String>()
        val a = list.add("a")

        assertTrue(list.rename(a.id, "  build  "))
        assertEquals(listOf("build"), names(list))

        list.rename(a.id, "x".repeat(100))
        assertEquals(TerminalSessionList.MAX_NAME_LENGTH, list[a.id]?.customName?.length)

        list.rename(a.id, "   ")
        assertEquals(listOf("Shell 1"), names(list))
    }

    @Test
    fun `unknown ids change nothing`() {
        val list = TerminalSessionList<String>()
        val a = list.add("a")

        assertFalse(list.select(99))
        assertFalse(list.rename(99, "x"))
        assertNull(list.remove(99))
        assertEquals(a.id, list.selectedId)
        assertEquals(1, list.size)
    }

    @Test
    fun `sessions are found by identity and cleared together`() {
        val list = TerminalSessionList<String>()
        val a = list.add("a")
        list.add("b")

        assertEquals(a.id, list.find("a")?.id)
        assertEquals(listOf("a", "b"), list.clear().map { it.session })
        assertTrue(list.isEmpty)
        assertNull(list.selected)
    }
}
