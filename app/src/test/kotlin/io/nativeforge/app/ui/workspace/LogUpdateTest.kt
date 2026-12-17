package io.nativeforge.app.ui.workspace

import io.nativeforge.core.common.text.AnsiColor
import io.nativeforge.core.common.text.AnsiSpan
import io.nativeforge.core.common.text.AnsiStyle
import io.nativeforge.core.common.text.AnsiText
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertSame
import kotlin.test.assertTrue

class LogUpdateTest {
    private fun line(text: String) = LogLine(text, isError = false)

    @Test
    fun appendingLinesIsIncremental() {
        val a = line("a"); val b = line("b"); val c = line("c")
        assertEquals(LogUpdate.Incremental(0, listOf(c)), planLogUpdate(listOf(a, b), listOf(a, b, c)))
    }

    @Test
    fun trimmingAndAppendingIsIncremental() {
        val a = line("a"); val b = line("b"); val c = line("c"); val d = line("d")
        val old = listOf(a, b, c)
        val new = (old + d).takeLast(3)
        assertEquals(LogUpdate.Incremental(1, listOf(d)), planLogUpdate(old, new))
    }

    @Test
    fun equalContentButNewInstancesIsReplace() {
        // A new build with the same output must not be merged into the old text.
        assertEquals(LogUpdate.Replace, planLogUpdate(listOf(line("a")), listOf(line("a"), line("b"))))
    }

    @Test
    fun clearedOrFirstLogIsReplace() {
        val a = line("a")
        assertEquals(LogUpdate.Replace, planLogUpdate(listOf(a), emptyList()))
        assertEquals(LogUpdate.Replace, planLogUpdate(emptyList(), listOf(a)))
        assertEquals(LogUpdate.None, planLogUpdate(emptyList(), emptyList()))
    }

    @Test
    fun sameLinesInNewListIsNone() {
        val a = line("a"); val b = line("b")
        assertEquals(LogUpdate.None, planLogUpdate(listOf(a, b), listOf(a, b)))
    }

    @Test
    fun charsOfFirstLinesCountsNewlines() {
        val lines = listOf(line("abc"), line(""), line("de"))
        assertEquals(0, charsOfFirstLines(lines, 0))
        assertEquals(4, charsOfFirstLines(lines, 1))
        assertEquals(5, charsOfFirstLines(lines, 2))
    }

    @Test
    fun appendCappedKeepsOldInstancesAndTheLimit() {
        val a = line("a"); val b = line("b"); val c = line("c"); val d = line("d"); val e = line("e")
        val old = listOf(a, b, c)
        val next = appendCapped(old, listOf(d, e), max = 4)
        assertEquals(listOf(b, c, d, e), next)
        assertEquals(LogUpdate.Incremental(1, listOf(d, e)), planLogUpdate(old, next))
        assertEquals(listOf(a, b, c, d), appendCapped(old, listOf(d), max = 10))
        assertSame(old, appendCapped(old, emptyList(), max = 10))
    }

    @Test
    fun appendCappedWithABatchLargerThanTheLimitKeepsItsEnd() {
        val batch = (1..5).map { line("$it") }
        assertEquals(batch.takeLast(3), appendCapped(listOf(line("old")), batch, max = 3))
    }

    @Test
    fun veryLongLinesAreShortened() {
        val shown = logLine("x".repeat(30), isError = true, maxChars = 10)
        assertEquals("x".repeat(10) + " … (20 more characters)", shown.text)
        assertTrue(shown.isError)
        assertEquals("short", logLine("short", false, maxChars = 10).text)
    }

    @Test
    fun veryLongStyledLinesKeepOnlyTheSpansOfTheShownPart() {
        val parsed = AnsiText.parse("ab\u001b[31m" + "x".repeat(20) + "\u001b[32mtail")
        val shown = logLine(parsed, isError = false, maxChars = 10)
        assertEquals("ab" + "x".repeat(8) + " … (16 more characters)", shown.text)
        assertEquals(listOf(AnsiSpan(2, 10, AnsiStyle(foreground = AnsiColor.Indexed(1)))), shown.spans)
    }
}
