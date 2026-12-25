package io.nativeforge.core.packages

import io.nativeforge.core.packages.model.TransferRate
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class TransferRateTest {
    private val rate = TransferRate(windowMillis = 5_000)

    @Test
    fun `there is no speed before a second was measured`() {
        assertNull(rate.bytesPerSecond)
        rate.add(0, 0)
        rate.add(500, 500)
        assertNull(rate.bytesPerSecond)
        assertNull(rate.secondsLeft(100))
    }

    @Test
    fun `the time left follows the speed`() {
        rate.add(0, 0)
        rate.add(2_000, 2_000)
        assertEquals(1_000L, rate.bytesPerSecond)
        assertEquals(5L, rate.secondsLeft(4_001))
    }

    @Test
    fun `only the last seconds count`() {
        (0L..10L).forEach { rate.add(it * 1_000, it * 1_000) }
        // The connection drops to a tenth of its speed.
        (1L..10L).forEach { rate.add(10_000 + it * 100, 10_000 + it * 1_000) }
        assertEquals(100L, rate.bytesPerSecond)
    }

    @Test
    fun `a stalled download has no time left to show`() {
        rate.add(1_000, 0)
        rate.add(1_000, 3_000)
        assertNull(rate.bytesPerSecond)
        assertNull(rate.secondsLeft(10))
    }
}
