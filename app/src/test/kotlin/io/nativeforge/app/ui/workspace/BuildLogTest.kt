package io.nativeforge.app.ui.workspace

import io.nativeforge.core.common.text.AnsiColor
import io.nativeforge.core.common.text.AnsiSpan
import io.nativeforge.core.common.text.AnsiStyle
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

@OptIn(ExperimentalCoroutinesApi::class)
class BuildLogTest {

    @Test
    fun `lines are published in batches`() = runTest {
        val log = BuildLog(backgroundScope, maxLines = 100, flushMillis = 50)
        log.append("a", false)
        log.append("b", true)
        assertTrue(log.lines.value.isEmpty())

        advanceTimeBy(51)
        runCurrent()
        assertEquals(listOf(LogLine("a", false), LogLine("b", true)), log.lines.value)
    }

    @Test
    fun `flush publishes at once`() = runTest {
        val log = BuildLog(backgroundScope)
        log.append("done", false)
        log.flush()
        assertEquals(listOf("done"), log.lines.value.map { it.text })
    }

    @Test
    fun `only the last lines are kept`() = runTest {
        val log = BuildLog(backgroundScope, maxLines = 3)
        (1..5).forEach { log.append("$it", false) }
        log.flush()
        assertEquals(listOf("3", "4", "5"), log.lines.value.map { it.text })
    }

    @Test
    fun `clear drops queued lines too`() = runTest {
        val log = BuildLog(backgroundScope)
        log.append("old", false)
        log.flush()
        log.append("queued", false)
        log.clear()
        advanceTimeBy(1_000)
        runCurrent()
        assertTrue(log.lines.value.isEmpty())
    }

    @Test
    fun `very long lines are cut`() = runTest {
        val log = BuildLog(backgroundScope)
        log.append("x".repeat(MAX_LOG_LINE_CHARS + 10), false)
        log.flush()
        assertTrue(log.lines.value.single().text.endsWith("(10 more characters)"))
    }

    @Test
    fun `styled lines keep their colors as spans over plain text`() = runTest {
        val log = BuildLog(backgroundScope)
        log.appendStyled("\u001b[1;31merror:\u001b[0m oops", isError = true)
        log.flush()
        val line = log.lines.value.single()
        assertEquals("error: oops", line.text)
        assertEquals(listOf(AnsiSpan(0, 6, AnsiStyle(foreground = AnsiColor.Indexed(1), bold = true))), line.spans)
    }

    @Test
    fun `a color left on continues on the next line of the same stream only`() = runTest {
        val log = BuildLog(backgroundScope)
        log.appendStyled("\u001b[32mgreen", isError = false)
        log.appendStyled("plain error", isError = true)
        log.appendStyled("still green\u001b[0m", isError = false)
        log.append("own message", isError = false)
        log.flush()
        val green = AnsiStyle(foreground = AnsiColor.Indexed(2))
        assertEquals(
            listOf(
                listOf(AnsiSpan(0, 5, green)),
                emptyList(),
                listOf(AnsiSpan(0, 11, green)),
                emptyList(),
            ),
            log.lines.value.map { it.spans },
        )
    }

    @Test
    fun `clear forgets a color left on`() = runTest {
        val log = BuildLog(backgroundScope)
        log.appendStyled("\u001b[35mmagenta", isError = false)
        log.clear()
        log.appendStyled("new build", isError = false)
        log.flush()
        assertTrue(log.lines.value.single().spans.isEmpty())
    }

    @Test
    fun `lines without carry start plain`() = runTest {
        val log = BuildLog(backgroundScope)
        log.appendStyled("\u001b[35mone", isError = false, carry = false)
        log.appendStyled("two", isError = false, carry = false)
        log.flush()
        assertTrue(log.lines.value.last().spans.isEmpty())
    }
}
