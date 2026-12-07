package io.nativeforge.app.ui.workspace

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class LogLine(val text: String, val isError: Boolean)

/**
 * The output panel's lines. Lines are queued and published at most every [flushMillis]: a build
 * printing thousands of lines then costs a few list copies and redraws instead of one per line.
 * Only the last [maxLines] are kept. Not thread-safe: call it from [scope]'s (main) thread.
 */
internal class BuildLog(
    private val scope: CoroutineScope,
    private val maxLines: Int = MAX_LINES,
    private val flushMillis: Long = FLUSH_MS,
) {
    private val _lines = MutableStateFlow<List<LogLine>>(emptyList())
    val lines: StateFlow<List<LogLine>> = _lines.asStateFlow()
    private val pending = ArrayList<LogLine>()
    private var flushJob: Job? = null

    fun append(text: String, isError: Boolean) {
        pending += logLine(text, isError)
        if (flushJob?.isActive == true) return
        flushJob = scope.launch {
            delay(flushMillis)
            flush()
        }
    }

    /** Publishes the queued lines now (end of a build, so the last lines show at once). */
    fun flush() {
        flushJob?.cancel()
        flushJob = null
        if (pending.isEmpty()) return
        val batch = pending.toList()
        pending.clear()
        _lines.update { appendCapped(it, batch, maxLines) }
    }

    fun clear() {
        flushJob?.cancel()
        flushJob = null
        pending.clear()
        _lines.value = emptyList()
    }

    private companion object {
        const val MAX_LINES = 2000
        const val FLUSH_MS = 50L
    }
}
