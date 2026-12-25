package io.nativeforge.core.packages.model

/**
 * Speed of a download over the last [windowMillis], from the byte counts given to [add]. A
 * window follows a connection that slows down, which an average since the start would hide.
 * Not thread-safe.
 */
class TransferRate(private val windowMillis: Long = 5_000) {
    private val samples = ArrayDeque<Sample>()

    private class Sample(val bytes: Long, val atMillis: Long)

    /** [totalBytes] had been transferred at [nowMillis] (any clock that only moves forward). */
    fun add(totalBytes: Long, nowMillis: Long) {
        samples.addLast(Sample(totalBytes, nowMillis))
        // Keep one sample older than the window, so that rare reports still give a speed.
        while (samples.size > 2 && nowMillis - samples[1].atMillis >= windowMillis) samples.removeFirst()
    }

    /** Null until [MIN_SPAN_MILLIS] were measured, or when nothing arrived meanwhile. */
    val bytesPerSecond: Long?
        get() {
            if (samples.size < 2) return null
            val elapsed = samples.last().atMillis - samples.first().atMillis
            if (elapsed < MIN_SPAN_MILLIS) return null
            return ((samples.last().bytes - samples.first().bytes) * 1000 / elapsed).takeIf { it > 0 }
        }

    /** Seconds until [remainingBytes] more arrive at the current speed; null while it is unknown. */
    fun secondsLeft(remainingBytes: Long): Long? = bytesPerSecond?.let { (remainingBytes + it - 1) / it }

    private companion object {
        const val MIN_SPAN_MILLIS = 1_000L
    }
}
