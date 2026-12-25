package io.nativeforge.core.common.coroutines

import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class SlowNoticeTest {
    private val calls = mutableListOf<String>()

    private suspend fun <T> noticed(block: suspend () -> T): T =
        withSlowNotice(show = { calls += "show" }, hide = { calls += "hide" }, afterMillis = 200, block = block)

    @Test
    fun `a quick action shows nothing`() = runTest {
        assertEquals(7, noticed { delay(100); 7 })
        advanceUntilIdle()
        assertEquals(emptyList(), calls)
    }

    @Test
    fun `a slow action is announced while it runs`() = runTest {
        val job = launch { noticed { delay(1_000) } }
        advanceTimeBy(201)
        assertEquals(listOf("show"), calls)
        job.join()
        assertEquals(listOf("show", "hide"), calls)
    }

    @Test
    fun `the notice goes away when the action fails or is cancelled`() = runTest {
        assertFailsWith<IllegalStateException> { noticed { delay(500); error("disk full") } }
        assertEquals(listOf("show", "hide"), calls)

        val job = launch { noticed { delay(5_000) } }
        advanceTimeBy(300)
        job.cancel()
        job.join()
        assertEquals(listOf("show", "hide", "show", "hide"), calls)
    }
}
