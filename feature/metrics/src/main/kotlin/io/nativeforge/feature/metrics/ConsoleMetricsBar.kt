package io.nativeforge.feature.metrics

import android.content.Context
import android.view.View
import io.nativeforge.core.common.metrics.MetricsText

/**
 * The console's performance bar: one summary line above the terminal (so it never covers
 * the program's output); a tap shows the details. When the program exits it keeps its
 * final reading: CPU time, peak memory and run time.
 *
 * @param pid the program's process id: 0 before it started, -1 after it exited.
 */
class ConsoleMetricsBar(context: Context, pid: () -> Int) {

    private val bar = MetricsOverlayView(context, strip = true)
    private var expanded = false
    private var last: MetricsUpdate? = null
    private val monitor = PerformanceMonitor(context, pid = pid) { update ->
        last = update
        render(update)
    }

    /** The bar to put above the terminal. */
    val view: View get() = bar

    init {
        bar.setOnClickListener {
            expanded = !expanded
            last?.let(::render)
        }
        bar.contentDescription = context.getString(R.string.metrics_console_description)
    }

    fun onStart() = monitor.start()

    fun onStop() = monitor.stop()

    private fun render(update: MetricsUpdate) {
        val summary = MetricsText.consoleSummary(update.process, update.runMillis)
        val lines = if (expanded) listOf(summary) + MetricsText.consoleDetails(update.process, update.device) else listOf(summary)
        bar.show(lines)
    }
}
