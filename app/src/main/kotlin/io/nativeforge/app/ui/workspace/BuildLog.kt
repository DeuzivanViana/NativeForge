package io.nativeforge.app.ui.workspace

import io.nativeforge.core.common.text.AnsiSpan
import io.nativeforge.core.common.text.AnsiStyle
import io.nativeforge.core.common.text.AnsiText
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** One line of the output panel: plain [text], with the [spans] its ANSI colors gave it. */
data class LogLine(val text: String, val isError: Boolean, val spans: List<AnsiSpan> = emptyList())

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

    /** The style a tool left on at the end of its last line, per stream (false: stdout, true: stderr). */
    private val carried = mutableMapOf<Boolean, AnsiStyle>()

    /**
     * Appends a line NativeForge wrote itself, shown as is. These come between steps (step
     * names, results), so a color the previous tool left on ends here.
     */
    fun append(text: String, isError: Boolean) {
        carried.clear()
        add(logLine(text, isError))
    }

    /**
     * Appends a line a tool or program printed, showing its ANSI colors. With [carry], a color it
     * left on continues on the next styled line of the same stream, as in a terminal.
     */
    fun appendStyled(text: String, isError: Boolean, carry: Boolean = true) {
        val parsed = AnsiText.parse(text, if (carry) carried[isError] ?: AnsiStyle.DEFAULT else AnsiStyle.DEFAULT)
        if (carry) carried[isError] = parsed.endStyle
        add(logLine(parsed, isError))
    }

    private fun add(line: LogLine) {
        pending += line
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
        carried.clear()
        _lines.value = emptyList()
    }

    private companion object {
        const val MAX_LINES = 2000
        const val FLUSH_MS = 50L
    }
}
