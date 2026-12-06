package io.nativeforge.feature.runner

import android.app.Activity
import android.util.Log
import io.nativeforge.core.common.metrics.FrameCounters
import io.nativeforge.core.project.runtime.LaunchSpec
import io.nativeforge.feature.metrics.PerformanceOverlay

/** The native frame counter in the shim (frame_stats.c). */
internal object FrameCounter {
    private const val HISTORY = 512

    init {
        System.loadLibrary("nativeforge_shim")
    }

    /** Redirects the present calls of the libraries loaded so far; returns how many it found. */
    @JvmStatic external fun install(): Int

    @JvmStatic private external fun read(totals: LongArray, intervals: IntArray): Int

    fun read(): FrameCounters {
        val totals = LongArray(2)
        val intervals = IntArray(HISTORY)
        val count = read(totals, intervals)
        return FrameCounters(totals[0], totals[1], intervals.copyOf(count))
    }
}

/**
 * Sets up the performance overlay for a graphical host when the launch spec asks for it,
 * after the program's libraries are loaded (so the frame counter can hook them). Streamed
 * runs show none: the program is in the browser.
 */
internal object RunnerPerformance {
    private const val TAG = "RunnerPerformance"

    fun create(activity: Activity, spec: LaunchSpec?, streamed: Boolean): PerformanceOverlay? {
        if (spec?.performanceOverlay != true || streamed) return null
        val hooked = runCatching { FrameCounter.install() }
            .onFailure { Log.w(TAG, "Frame counter unavailable", it) }
            .getOrDefault(0)
        if (hooked == 0) Log.i(TAG, "No present call found to count frames; the overlay shows no FPS")
        return PerformanceOverlay(activity, if (hooked > 0) FrameCounter::read else null)
    }
}
