package io.nativeforge.core.common.gesture

import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class EdgeSwipeTrackerTest {
    // 1 px per dp keeps the numbers readable.
    private val config = EdgeSwipeTracker.Config(edgeWidth = 32f, minDistance = 80f, maxSlope = 0.5f, maxDurationMs = 500)

    private fun swipe(vararg points: Triple<Float, Float, Long>): Boolean {
        val tracker = EdgeSwipeTracker(config)
        val (x0, y0, t0) = points.first()
        tracker.down(x0, y0, t0)
        points.drop(1).dropLast(1).forEach { (x, y, t) -> tracker.move(x, y, t) }
        val (x1, y1, t1) = points.last()
        return tracker.up(x1, y1, t1)
    }

    @Test
    fun `quick horizontal swipe from the edge opens`() {
        assertTrue(swipe(Triple(10f, 300f, 0L), Triple(60f, 305f, 80L), Triple(120f, 310f, 160L)))
    }

    @Test
    fun `swipe that starts away from the edge does not open`() {
        assertFalse(swipe(Triple(200f, 300f, 0L), Triple(260f, 300f, 80L), Triple(340f, 300f, 160L)))
    }

    @Test
    fun `short swipe does not open`() {
        assertFalse(swipe(Triple(10f, 300f, 0L), Triple(40f, 300f, 60L), Triple(70f, 300f, 120L)))
    }

    @Test
    fun `diagonal scroll does not open`() {
        assertFalse(swipe(Triple(10f, 300f, 0L), Triple(60f, 360f, 80L), Triple(130f, 400f, 160L)))
    }

    @Test
    fun `vertical wobble in the middle of the gesture cancels it`() {
        // Ends level with the start, but scrolled the code 120 px on the way.
        assertFalse(swipe(Triple(10f, 300f, 0L), Triple(50f, 420f, 80L), Triple(130f, 300f, 160L)))
    }

    @Test
    fun `slow drag does not open`() {
        assertFalse(swipe(Triple(10f, 300f, 0L), Triple(60f, 300f, 400L), Triple(130f, 300f, 900L)))
    }

    @Test
    fun `leftward swipe does not open`() {
        assertFalse(swipe(Triple(30f, 300f, 0L), Triple(5f, 300f, 80L), Triple(0f, 300f, 160L)))
    }

    @Test
    fun `second finger cancels the gesture`() {
        val tracker = EdgeSwipeTracker(config)
        tracker.down(10f, 300f, 0L)
        tracker.move(60f, 300f, 50L)
        tracker.cancel()
        assertFalse(tracker.up(130f, 300f, 120L))
    }

    @Test
    fun `tracker can be reused after a finished gesture`() {
        val tracker = EdgeSwipeTracker(config)
        tracker.down(200f, 300f, 0L)
        assertFalse(tracker.up(300f, 300f, 100L))
        tracker.down(10f, 300f, 1000L)
        assertTrue(tracker.up(120f, 300f, 1100L))
    }

    @Test
    fun `up without down does not open`() {
        assertFalse(EdgeSwipeTracker(config).up(120f, 300f, 100L))
    }
}
