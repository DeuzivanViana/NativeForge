package io.nativeforge.core.common.metrics

import io.nativeforge.core.common.ThermalLevel
import java.util.Locale

/** What only Android can tell (battery, thermal status, allocator and graphics memory); null fields are unknown. */
data class DeviceReading(
    val batteryCelsius: Double? = null,
    /** Battery discharge power in watts (positive while draining). */
    val batteryWatts: Double? = null,
    val thermal: ThermalLevel? = null,
    val systemAvailableBytes: Long? = null,
    /** malloc() heap in use by the process (all native code, the program included). */
    val nativeHeapBytes: Long? = null,
    /** Graphics memory (EGL/GL textures and buffers) the driver reports for the process. */
    val graphicsBytes: Long? = null,
)

/** Turns readings into the overlay's short lines. */
object MetricsText {

    /**
     * The graphical overlay: short lines (about 45 characters at most, so they fit a phone in
     * portrait without wrapping), unknown values left out.
     */
    fun lines(process: ProcessSample, frames: FrameSummary?, gpu: GpuReading?, device: DeviceReading?, framesExpected: Boolean): List<String> = buildList {
        if (frames != null) add(frameLine(frames)) else if (framesExpected) add("FPS – (no frames presented)")
        gpuLine(frames, gpu)?.let(::add)
        add(cpuLine(process))
        add(memoryLine(process, device))
        extraMemoryLine(process, device)?.let(::add)
        add(threadLine(process))
        topThreadLine(process)?.let(::add)
        device?.let(::deviceLine)?.let(::add)
    }

    /** The console's one-line summary, and the final one once the program has exited. */
    fun consoleSummary(process: ProcessSample, runMillis: Long): String = if (process.alive) {
        listOfNotNull(
            "CPU ${process.cpuPercent?.let(::percent) ?: "–"}",
            "RAM ${process.status.rssBytes?.let(::bytes) ?: "–"}" + (process.status.peakRssBytes?.let { " (peak ${bytes(it)})" } ?: ""),
            process.status.threads?.let { "$it thread" + if (it == 1) "" else "s" },
            duration(runMillis),
        ).joinToString(" · ")
    } else {
        listOfNotNull(
            "Exited",
            "CPU time ${seconds(process.cpuTimeMs)}".takeIf { process.cpuTimeMs > 0 },
            process.status.peakRssBytes?.let { "peak RAM ${bytes(it)}" },
            duration(runMillis),
        ).joinToString(" · ")
    }

    /** The console's expanded details (below the summary). */
    fun consoleDetails(process: ProcessSample, device: DeviceReading?): List<String> = buildList {
        add(cpuLine(process))
        add(memoryLine(process, null))
        extraMemoryLine(process, device)?.let(::add)
        add(threadLine(process))
        topThreadLine(process)?.let(::add)
        device?.let(::deviceLine)?.let(::add)
    }

    fun frameLine(frames: FrameSummary): String = buildString {
        append("FPS ").append(fixed(frames.fps, 1))
        append(" · ").append(fixed(frames.averageMs, 1)).append(" ms")
        append(" · worst ").append(fixed(frames.worstMs, 1))
        if (frames.slowFrames > 0) append(" · ${frames.slowFrames} slow")
    }

    /** Time blocked in present calls (GPU or vsync wait) and the GPU's load and clock where readable. */
    fun gpuLine(frames: FrameSummary?, gpu: GpuReading?): String? = listOfNotNull(
        frames?.presentMs?.let { "Swap wait ${fixed(it, 1)} ms" },
        gpu?.takeIf { it.loadPercent != null || it.clockMhz != null }?.let {
            listOfNotNull("GPU", it.loadPercent?.let { load -> "$load%" }, it.clockMhz?.let { mhz -> "$mhz MHz" }).joinToString(" ")
        },
    ).takeIf { it.isNotEmpty() }?.joinToString(" · ")

    fun cpuLine(process: ProcessSample): String = buildString {
        append("CPU ")
        val cpu = process.cpuPercent
        if (cpu == null) append("–") else append(percent(cpu)).append(" (").append(fixed(cpu / 100, 1)).append(" of ${process.cpuCount} cores)")
        if (process.coreClocksMhz.isNotEmpty()) {
            val low = process.coreClocksMhz.min()
            val high = process.coreClocksMhz.max()
            append(" · ").append(if (low == high) ghz(high) else "${ghzNumber(low)}–${ghz(high)}")
        }
    }

    fun memoryLine(process: ProcessSample, device: DeviceReading?): String = buildString {
        val status = process.status
        append("RAM ").append(status.rssBytes?.let(::bytes) ?: "–")
        status.peakRssBytes?.let { append(" (peak ").append(bytes(it)).append(")") }
        val heap = device?.nativeHeapBytes ?: status.anonBytes
        heap?.let { append(" · heap ").append(bytes(it)) }
    }

    /** Graphics memory, swap and the system's free memory, when known. */
    fun extraMemoryLine(process: ProcessSample, device: DeviceReading?): String? = listOfNotNull(
        device?.graphicsBytes?.takeIf { it > 0 }?.let { "GPU mem ${bytes(it)}" },
        process.status.swapBytes?.takeIf { it > 0 }?.let { "swap ${bytes(it)}" },
        device?.systemAvailableBytes?.let { "free ${bytes(it)}" },
    ).takeIf { it.isNotEmpty() }?.joinToString(" · ")

    fun threadLine(process: ProcessSample): String = buildString {
        append("Threads ").append(process.status.threads ?: "–")
        process.contextSwitchesPerSecond?.let { append(" · ").append(count(it)).append(" ctx/s") }
        process.majorFaultsPerSecond?.takeIf { it >= 1 }?.let { append(" · ").append(count(it)).append(" faults/s") }
    }

    /** The two busiest threads by name (names are at most 15 characters). */
    fun topThreadLine(process: ProcessSample): String? = process.topThreads.take(2)
        .takeIf { it.isNotEmpty() }
        ?.joinToString(" · ", prefix = "Top ") { "${it.name} ${percent(it.cpuPercent)}" }

    fun deviceLine(device: DeviceReading): String? = listOfNotNull(
        device.batteryCelsius?.let { "Battery ${fixed(it, 1)} °C" },
        device.batteryWatts?.takeIf { it > 0 }?.let { "${fixed(it, 1)} W" },
        device.thermal?.let { "thermal ${it.name.lowercase(Locale.ROOT)}" },
    ).takeIf { it.isNotEmpty() }?.joinToString(" · ")

    /** The collapsed overlay's single line: FPS when frames are counted, otherwise CPU and memory. */
    fun compact(process: ProcessSample, frames: FrameSummary?): String = when {
        frames != null -> "FPS ${fixed(frames.fps, 0)} · ${fixed(frames.averageMs, 1)} ms"
        else -> "CPU ${process.cpuPercent?.let(::percent) ?: "–"} · ${process.status.rssBytes?.let(::bytes) ?: "–"}"
    }

    /**
     * Fits [lines] into [maxWidth] (as [measure] counts it): a line that is too wide breaks at
     * its " · " separators, continuing indented; a part that is still too wide breaks
     * anywhere. Returns the lines to draw and, for each, the index of the line it came from.
     */
    fun wrap(lines: List<String>, maxWidth: Float, measure: (String) -> Float): List<Pair<String, Int>> = buildList {
        lines.forEachIndexed { index, line ->
            if (measure(line) <= maxWidth) {
                add(line to index)
                return@forEachIndexed
            }
            var current = ""
            fun flush() {
                if (current.isNotEmpty()) add(current to index)
                current = ""
            }
            line.split(SEPARATOR).forEach { part ->
                val candidate = if (current.isEmpty()) (if (isEmpty() || last().second != index) part else INDENT + part) else current + SEPARATOR + part
                if (measure(candidate) <= maxWidth) {
                    current = candidate
                    return@forEach
                }
                flush()
                var rest = if (isEmpty() || last().second != index) part else INDENT + part
                while (measure(rest) > maxWidth && rest.length > INDENT.length + 1) {
                    var cut = rest.length - 1
                    while (cut > INDENT.length + 1 && measure(rest.substring(0, cut)) > maxWidth) cut--
                    add(rest.substring(0, cut) to index)
                    rest = INDENT + rest.substring(cut).trimStart()
                }
                current = rest
            }
            flush()
        }
    }

    private const val SEPARATOR = " · "
    private const val INDENT = "  "

    fun bytes(value: Long): String = when {
        value >= 1L shl 30 -> "${fixed(value / (1024.0 * 1024 * 1024), 2)} GB"
        value >= 100L shl 20 -> "${value shr 20} MB"
        value >= 1L shl 20 -> "${fixed(value / (1024.0 * 1024), 1)} MB"
        else -> "${value shr 10} KB"
    }

    fun duration(millis: Long): String {
        val total = millis.coerceAtLeast(0) / 1000
        val hours = total / 3600
        val minutes = total / 60 % 60
        val secs = total % 60
        return if (hours > 0) String.format(Locale.ROOT, "%d:%02d:%02d", hours, minutes, secs)
        else String.format(Locale.ROOT, "%02d:%02d", minutes, secs)
    }

    private fun seconds(millis: Long) = "${fixed(millis / 1000.0, 2)} s"

    private fun percent(value: Double) = "${value.toLong().coerceAtLeast(0)}%"

    private fun count(value: Double) = if (value >= 1000) "${fixed(value / 1000, 1)}k" else value.toLong().toString()

    private fun ghzNumber(mhz: Int) = fixed(mhz / 1000.0, 1)

    private fun ghz(mhz: Int) = "${ghzNumber(mhz)} GHz"

    private fun fixed(value: Double, decimals: Int) = String.format(Locale.ROOT, "%.${decimals}f", value)
}
