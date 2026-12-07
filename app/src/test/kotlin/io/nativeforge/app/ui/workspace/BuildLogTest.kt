package io.nativeforge.app.ui.workspace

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
}
