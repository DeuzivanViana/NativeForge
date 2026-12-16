package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.systemGestures
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import io.nativeforge.core.common.gesture.EdgeSwipeTracker

/**
 * The rules for the explorer's swipe (see [EdgeSwipeTracker]) in pixels. The edge zone starts
 * after the system back-gesture area on the left, which the system keeps for itself.
 */
@Composable
fun rememberExplorerSwipeConfig(): EdgeSwipeTracker.Config {
    val density = LocalDensity.current
    // The app has no RTL layout (no android:supportsRtl), so the explorer always comes from the left.
    val systemEdge = WindowInsets.systemGestures.getLeft(density, LayoutDirection.Ltr)
    return remember(density, systemEdge) {
        with(density) {
            EdgeSwipeTracker.Config(
                edgeWidth = systemEdge + EDGE_ZONE.toPx(),
                minDistance = MIN_DISTANCE.toPx(),
                maxSlope = MAX_SLOPE,
                maxDurationMs = MAX_DURATION_MS,
            )
        }
    }
}

/**
 * Calls [onOpen] after a deliberate swipe in from the left edge; null [config] turns it off.
 * It watches touches on the way down without consuming them, so the editor keeps scrolling and
 * selecting text as usual, and it decides only when the finger lifts. [onOpen] is read when the
 * gesture ends, so it may capture state but must stay valid for the life of this modifier.
 */
fun Modifier.explorerEdgeSwipe(config: EdgeSwipeTracker.Config?, onOpen: () -> Unit): Modifier {
    if (config == null) return this
    return pointerInput(config) {
        val tracker = EdgeSwipeTracker(config)
        awaitEachGesture {
            val down = awaitFirstDown(requireUnconsumed = false, pass = PointerEventPass.Initial)
            tracker.down(down.position.x, down.position.y, down.uptimeMillis)
            while (true) {
                val event = awaitPointerEvent(PointerEventPass.Initial)
                // A second finger means pinch zoom or a two-finger scroll.
                if (event.changes.size > 1) tracker.cancel()
                val change = event.changes.firstOrNull { it.id == down.id }
                if (change == null) {
                    tracker.cancel()
                    break
                }
                if (!change.pressed) {
                    if (tracker.up(change.position.x, change.position.y, change.uptimeMillis)) onOpen()
                    break
                }
                tracker.move(change.position.x, change.position.y, change.uptimeMillis)
            }
        }
    }
}

// Wide enough to hit on purpose (it covers the line-number gutter), narrow enough that a
// scroll started over the code never counts.
private val EDGE_ZONE = 32.dp

// About a fifth of a phone's width: well past touch slop and past a casual horizontal scroll.
private val MIN_DISTANCE = 80.dp

// Vertical travel may be at most half the horizontal travel (about 27 degrees off level).
private const val MAX_SLOPE = 0.5f

// A flick, not a slow drag while reading.
private const val MAX_DURATION_MS = 500L
