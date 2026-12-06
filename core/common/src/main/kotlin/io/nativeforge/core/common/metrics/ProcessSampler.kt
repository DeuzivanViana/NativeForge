package io.nativeforge.core.common.metrics

/** CPU use of one thread over a sample. */
data class ThreadLoad(val name: String, val cpuPercent: Double)

/** One reading of a process, compared with the previous one. */
data class ProcessSample(
    /** False once the process is gone; the other fields then hold the last reading. */
    val alive: Boolean,
    /** Share of one core (100 = one core busy); null on the first sample. */
    val cpuPercent: Double?,
    val cpuCount: Int,
    /** Total CPU time (user + system) since the process started, in milliseconds. */
    val cpuTimeMs: Long,
    val status: ProcStatus,
    /** The busiest threads of the sample, busiest first. */
    val topThreads: List<ThreadLoad>,
    val majorFaultsPerSecond: Double?,
    val contextSwitchesPerSecond: Double?,
    /** Current clock of each CPU core in MHz (cores that do not report it are left out). */
    val coreClocksMhz: List<Int>,
)

/**
 * Reads a process from procfs: `/proc/self` for the runner's own process (graphical
 * programs run inside it) or `/proc/<pid>` for a console program (a child of the app,
 * same user, so its files are readable). Each [sample] reads a handful of small files;
 * nothing runs between samples.
 *
 * @param read returns a file's text, or null if it cannot be read.
 * @param list returns the names in a directory, or null.
 */
class ProcessSampler(
    private val processDir: String,
    private val read: (String) -> String?,
    private val list: (String) -> List<String>?,
    private val clockNanos: () -> Long,
    private val ticksPerSecond: Long,
    private val cpuCount: Int,
    private val topThreadCount: Int = 3,
    /** Thread names left out of the busiest threads (the overlay's own sampling thread). */
    private val hiddenThreads: Set<String> = emptySet(),
    private val sysCpuDir: String = "/sys/devices/system/cpu",
) {
    private var last: Previous? = null
    private var lastSample: ProcessSample? = null
    private var lastThreadTicks: Map<String, Long> = emptyMap()

    private data class Previous(val nanos: Long, val ticks: Long, val majorFaults: Long, val switches: Long?)

    fun sample(): ProcessSample {
        val now = clockNanos()
        val stat = read("$processDir/stat")?.let(ProcStat::parse)
        val status = read("$processDir/status")?.let(ProcStatus::parse)
        if (stat == null || status == null) return ended()
        val switches = status.voluntarySwitches?.let { it + (status.involuntarySwitches ?: 0) }
        val previous = last
        val elapsed = previous?.let { now - it.nanos } ?: 0
        val sample = ProcessSample(
            alive = true,
            cpuPercent = previous?.let { CpuLoad.percentOfOneCore(stat.cpuTicks - it.ticks, elapsed, ticksPerSecond) },
            cpuCount = cpuCount,
            cpuTimeMs = stat.cpuTicks * 1000 / ticksPerSecond.coerceAtLeast(1),
            status = status.copy(threads = status.threads ?: stat.threads),
            topThreads = topThreads(elapsed),
            majorFaultsPerSecond = previous?.let { perSecond(stat.majorFaults - it.majorFaults, elapsed) },
            contextSwitchesPerSecond = previous?.let { p -> if (switches != null && p.switches != null) perSecond(switches - p.switches, elapsed) else null },
            coreClocksMhz = coreClocks(),
        )
        last = Previous(now, stat.cpuTicks, stat.majorFaults, switches)
        lastSample = sample
        return sample
    }

    /** The last reading marked as ended, for a process that is gone (or whose id may now name another one). */
    fun ended(): ProcessSample =
        (lastSample?.copy(alive = false, cpuPercent = null, topThreads = emptyList()) ?: emptySample()).also { lastSample = it }

    private fun emptySample() = ProcessSample(false, null, cpuCount, 0, ProcStatus(), emptyList(), null, null, emptyList())

    private fun perSecond(delta: Long, elapsedNanos: Long): Double? =
        if (elapsedNanos <= 0) null else delta.coerceAtLeast(0) / (elapsedNanos / 1e9)

    private fun topThreads(elapsedNanos: Long): List<ThreadLoad> {
        if (topThreadCount <= 0) return emptyList()
        val taskDir = "$processDir/task"
        val ticks = HashMap<String, Long>()
        val names = HashMap<String, String>()
        list(taskDir).orEmpty().forEach { tid ->
            val stat = read("$taskDir/$tid/stat")?.let(ProcStat::parse) ?: return@forEach
            if (stat.name in hiddenThreads) return@forEach
            ticks[tid] = stat.cpuTicks
            names[tid] = stat.name
        }
        val previous = lastThreadTicks
        lastThreadTicks = ticks
        if (elapsedNanos <= 0) return emptyList()
        return ticks.mapNotNull { (tid, now) ->
            val before = previous[tid] ?: return@mapNotNull null
            val percent = CpuLoad.percentOfOneCore(now - before, elapsedNanos, ticksPerSecond) ?: return@mapNotNull null
            if (percent < 0.5) null else ThreadLoad(names.getValue(tid), percent)
        }.sortedByDescending { it.cpuPercent }.take(topThreadCount)
    }

    private fun coreClocks(): List<Int> =
        (0 until cpuCount).mapNotNull { core -> read("$sysCpuDir/cpu$core/cpufreq/scaling_cur_freq")?.let(CpuLoad::parseFrequencyMhz) }
}
