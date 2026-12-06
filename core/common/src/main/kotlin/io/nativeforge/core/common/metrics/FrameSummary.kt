package io.nativeforge.core.common.metrics

/**
 * Frame pacing over one overlay sample, from the frames the program presented
 * (eglSwapBuffers, SDL_GL_SwapWindow, SDL_RenderPresent or vkQueuePresentKHR).
 */
data class FrameSummary(
    val fps: Double,
    val averageMs: Double,
    val medianMs: Double,
    /** The slowest frame of the sample. */
    val worstMs: Double,
    /** Frames that took more than twice the median: visible stutters. */
    val slowFrames: Int,
    /**
     * Average time a present call blocked (waiting for vsync or for the GPU to finish
     * earlier frames). Close to the frame time: GPU or vsync bound; small: CPU bound.
     */
    val presentMs: Double?,
) {
    companion object {
        /**
         * @param frames frames presented during the sample (may exceed [intervalsMicros]'s size).
         * @param intervalsMicros the time between those frames, oldest first (the newest ones
         *   when the history holds fewer than [frames]).
         * @param presentMicros total time spent inside present calls during the sample.
         * @return null when no frame was presented.
         */
        fun of(frames: Long, elapsedNanos: Long, intervalsMicros: IntArray, presentMicros: Long?): FrameSummary? {
            if (frames <= 0 || elapsedNanos <= 0) return null
            val fps = frames / (elapsedNanos / 1e9)
            val sorted = intervalsMicros.filter { it > 0 }.sorted()
            if (sorted.isEmpty()) return FrameSummary(fps, 1000.0 / fps, 1000.0 / fps, 1000.0 / fps, 0, presentMicros?.let { it / 1000.0 / frames })
            val median = sorted[sorted.size / 2]
            return FrameSummary(
                fps = fps,
                averageMs = sorted.average() / 1000.0,
                medianMs = median / 1000.0,
                worstMs = sorted.last() / 1000.0,
                slowFrames = sorted.count { it > 2L * median },
                presentMs = presentMicros?.let { it / 1000.0 / frames },
            )
        }
    }
}

/** What the native frame counter has counted since the program started. */
class FrameCounters(
    val frames: Long,
    /** Total time spent inside present calls, in microseconds. */
    val presentMicros: Long,
    /** The time between the newest frames (up to the counter's history size), oldest first. */
    val newestIntervalsMicros: IntArray,
)

/** Turns successive [FrameCounters] into one [FrameSummary] per sample. */
class FrameTracker {
    private var last: FrameCounters? = null
    private var lastNanos = 0L

    /** @return the frames presented since the previous update, or null on the first one or with no new frame. */
    fun update(counters: FrameCounters, nowNanos: Long): FrameSummary? {
        val previous = last
        val elapsed = nowNanos - lastNanos
        last = counters
        lastNanos = nowNanos
        if (previous == null) return null
        val frames = counters.frames - previous.frames
        if (frames <= 0) return null
        val intervals = counters.newestIntervalsMicros
        val recent = if (frames >= intervals.size) intervals else intervals.copyOfRange(intervals.size - frames.toInt(), intervals.size)
        return FrameSummary.of(frames, elapsed, recent, counters.presentMicros - previous.presentMicros)
    }
}
