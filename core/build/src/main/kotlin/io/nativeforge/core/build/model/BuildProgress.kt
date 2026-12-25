package io.nativeforge.core.build.model

/**
 * Where a build is, folded from its [BuildEvent]s with [after]: how many steps are done, and
 * what runs now. CMake, Make and Ninja builds are one or two steps of ours, so the counters
 * those tools print (`[3/12]`, `[ 45%]`) are followed inside a step.
 */
data class BuildProgress(
    val total: Int = 0,
    val finished: Int = 0,
    /** Steps running now, in the order they were launched. */
    private val running: List<BuildStep> = emptyList(),
    private val tool: ToolProgress? = null,
    /** The running tool's last line of normal output. */
    private val line: String? = null,
) {
    /** What a build tool's own counter says: [fraction] 0..1 and the text after it. */
    data class ToolProgress(val counter: String, val fraction: Float, val label: String)

    /** 0..1, or null while it cannot be told (planning, or one step without a counter). */
    val fraction: Float?
        get() = when {
            total == 0 -> null
            tool != null -> (finished + tool.fraction) / total
            total == 1 -> null
            else -> finished.toFloat() / total
        }?.coerceIn(0f, 1f)

    /** What runs now, with its counter: `[3/12] Compiling src/main.cpp`. Null before the first step. */
    val current: String?
        get() {
            if (tool != null) return "[${tool.counter}] ${tool.label}"
            val step = running.lastOrNull() ?: return null
            // Alone, a step such as CMake's configure says more in its output than in its name.
            if (running.size == 1 && line != null) return "${step.description}: $line"
            return "[${finished + 1}/$total] ${step.description}"
        }

    fun after(event: BuildEvent): BuildProgress = when (event) {
        is BuildEvent.StepLaunched -> started(event.step, event.total)
        is BuildEvent.StepStarted -> started(event.step, event.total)
        is BuildEvent.Output -> {
            val text = event.line.trim()
            val counted = toolProgress(text)
            when {
                counted != null -> copy(tool = counted)
                // Compiler messages (and the held output of parallel steps) are no progress.
                text.startsWith(CMAKE_STATUS) && running.size == 1 -> copy(line = text.removePrefix(CMAKE_STATUS))
                else -> this
            }
        }
        is BuildEvent.StepFinished -> copy(finished = minOf(finished + 1, total), running = running - event.step, tool = null, line = null)
        else -> this
    }

    private fun started(step: BuildStep, total: Int) =
        if (step in running) copy(total = total) else copy(total = total, running = running + step)

    private companion object {
        const val CMAKE_STATUS = "-- "

        /** Ninja: `[3/12] Building CXX object main.cpp.o`. */
        val STEPS = Regex("""^\[\s*(\d{1,6})/(\d{1,6})\]\s+(.+)$""")

        /** CMake's Makefiles: `[ 45%] Building CXX object main.cpp.o`. */
        val PERCENT = Regex("""^\[\s*(\d{1,3})%\]\s+(.+)$""")

        fun toolProgress(line: String): ToolProgress? {
            STEPS.find(line)?.let { match ->
                val (done, total, label) = match.destructured
                if (total.toInt() == 0) return null
                return ToolProgress("$done/$total", done.toFloat() / total.toInt(), label)
            }
            return PERCENT.find(line)?.let { match ->
                val (percent, label) = match.destructured
                ToolProgress("$percent%", percent.toInt() / 100f, label)
            }
        }
    }
}
