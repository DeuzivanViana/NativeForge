package io.nativeforge.core.common.gesture

import kotlin.math.abs
import kotlin.math.max

/**
 * Decides whether one touch gesture was a deliberate swipe in from the leading edge, such as
 * the one that opens the workspace explorer. It only observes: the caller feeds it the pointer
 * positions and acts when [up] answers true, so the code underneath keeps scrolling as usual.
 *
 * A swipe counts only when all of these hold, so scrolling code never trips it:
 * - it starts within [Config.edgeWidth] of the leading edge;
 * - it travels at least [Config.minDistance] towards the trailing edge;
 * - it never strays vertically more than [Config.maxSlope] times its horizontal travel;
 * - it is over within [Config.maxDurationMs] (a slow drag is reading, not a swipe);
 * - a single finger does it ([cancel] when a second one lands, as in pinch zoom).
 *
 * X is measured from the leading edge, so callers in right-to-left layouts mirror it first.
 * Units are whatever the caller uses (pixels on Android) as long as they match [Config].
 */
class EdgeSwipeTracker(private val config: Config) {
    data class Config(
        val edgeWidth: Float,
        val minDistance: Float,
        val maxSlope: Float,
        val maxDurationMs: Long,
    )

    private var active = false
    private var startX = 0f
    private var startY = 0f
    private var startTime = 0L
    private var maxDy = 0f

    fun down(x: Float, y: Float, timeMs: Long) {
        active = x <= config.edgeWidth
        startX = x
        startY = y
        startTime = timeMs
        maxDy = 0f
    }

    fun move(x: Float, y: Float, timeMs: Long) {
        if (!active) return
        maxDy = max(maxDy, abs(y - startY))
        if (timeMs - startTime > config.maxDurationMs) active = false
    }

    fun cancel() {
        active = false
    }

    /** Ends the gesture; true when it was a swipe in from the edge. */
    fun up(x: Float, y: Float, timeMs: Long): Boolean {
        if (!active) return false
        active = false
        val dx = x - startX
        val dy = max(maxDy, abs(y - startY))
        return dx >= config.minDistance &&
            dy <= dx * config.maxSlope &&
            timeMs - startTime <= config.maxDurationMs
    }
}
