package io.nativeforge.core.common.metrics

/**
 * The fields of `/proc/<pid>/stat` (or `/proc/<pid>/task/<tid>/stat`) the performance
 * overlay reads. Times are in clock ticks (`sysconf(_SC_CLK_TCK)`, 100 on Android).
 */
data class ProcStat(
    /** The process or thread name (`comm`, at most 15 bytes). */
    val name: String,
    val state: Char,
    val minorFaults: Long,
    val majorFaults: Long,
    val userTicks: Long,
    val systemTicks: Long,
    val threads: Int,
    val rssPages: Long,
    /** The CPU the task last ran on. */
    val processor: Int,
) {
    val cpuTicks: Long get() = userTicks + systemTicks

    companion object {
        /**
         * Parses one stat line. The name sits in parentheses and may itself hold spaces or
         * parentheses, so the fields after it are counted from the last ')'.
         */
        fun parse(text: String): ProcStat? {
            val open = text.indexOf('(')
            val close = text.lastIndexOf(')')
            if (open < 0 || close < open) return null
            val fields = text.substring(close + 1).trim().split(' ').filter(String::isNotEmpty)
            // fields[0] is field 3 of proc(5) (state).
            fun long(field: Int): Long? = fields.getOrNull(field - 3)?.toLongOrNull()
            return ProcStat(
                name = text.substring(open + 1, close),
                state = fields.firstOrNull()?.firstOrNull() ?: return null,
                minorFaults = long(10) ?: return null,
                majorFaults = long(12) ?: return null,
                userTicks = long(14) ?: return null,
                systemTicks = long(15) ?: return null,
                threads = long(20)?.toInt() ?: return null,
                rssPages = long(24) ?: 0,
                processor = long(39)?.toInt() ?: -1,
            )
        }
    }
}

/** The fields of `/proc/<pid>/status` the overlay reads; sizes in bytes. Missing lines are null. */
data class ProcStatus(
    val rssBytes: Long? = null,
    /** Highest resident size since the process started (VmHWM). */
    val peakRssBytes: Long? = null,
    /** Heap, stacks and other private memory (RssAnon). */
    val anonBytes: Long? = null,
    /** Mapped files: the program, its libraries, mmap()ed assets (RssFile). */
    val fileBytes: Long? = null,
    val swapBytes: Long? = null,
    val threads: Int? = null,
    val voluntarySwitches: Long? = null,
    val involuntarySwitches: Long? = null,
) {
    companion object {
        fun parse(text: String): ProcStatus {
            val values = text.lineSequence().mapNotNull { line ->
                val colon = line.indexOf(':')
                if (colon <= 0) null else line.substring(0, colon) to line.substring(colon + 1).trim()
            }.toMap()
            fun kilobytes(key: String): Long? = values[key]?.substringBefore(' ')?.toLongOrNull()?.times(1024)
            fun number(key: String): Long? = values[key]?.toLongOrNull()
            return ProcStatus(
                rssBytes = kilobytes("VmRSS"),
                peakRssBytes = kilobytes("VmHWM"),
                anonBytes = kilobytes("RssAnon"),
                fileBytes = kilobytes("RssFile"),
                swapBytes = kilobytes("VmSwap"),
                threads = number("Threads")?.toInt(),
                voluntarySwitches = number("voluntary_ctxt_switches"),
                involuntarySwitches = number("nonvoluntary_ctxt_switches"),
            )
        }
    }
}

/** CPU arithmetic shared by the process and thread readings. */
object CpuLoad {
    /**
     * Share of one core used over [elapsedNanos], as `top` shows it: 100 is one core fully
     * busy, 400 four. Null when no time passed.
     */
    fun percentOfOneCore(deltaTicks: Long, elapsedNanos: Long, ticksPerSecond: Long): Double? {
        if (elapsedNanos <= 0 || ticksPerSecond <= 0) return null
        val busySeconds = deltaTicks.coerceAtLeast(0).toDouble() / ticksPerSecond
        return busySeconds / (elapsedNanos / 1e9) * 100.0
    }

    /** `scaling_cur_freq` (kHz) as MHz. */
    fun parseFrequencyMhz(text: String): Int? = text.trim().toLongOrNull()?.takeIf { it > 0 }?.let { (it / 1000).toInt() }
}
