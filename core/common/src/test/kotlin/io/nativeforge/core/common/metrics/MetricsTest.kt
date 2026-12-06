package io.nativeforge.core.common.metrics

import io.nativeforge.core.common.ThermalLevel
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class MetricsTest {

    private fun statLine(name: String, utime: Long, stime: Long, threads: Int = 4, majflt: Long = 0) =
        "1234 ($name) S 1 1234 1234 0 -1 4194560 500 0 $majflt 0 $utime $stime 0 0 20 0 $threads 0 99 123456789 3000 " +
            "18446744073709551615 1 1 0 0 0 0 0 0 0 0 0 0 17 5 0 0 0 0 0"

    @Test
    fun `stat parsing counts fields from the last parenthesis`() {
        val stat = assertNotNull(ProcStat.parse(statLine("my (odd) prog", utime = 150, stime = 50, threads = 7, majflt = 3)))
        assertEquals("my (odd) prog", stat.name)
        assertEquals('S', stat.state)
        assertEquals(500, stat.minorFaults)
        assertEquals(3, stat.majorFaults)
        assertEquals(200, stat.cpuTicks)
        assertEquals(7, stat.threads)
        assertEquals(3000, stat.rssPages)
        assertEquals(5, stat.processor)
        assertNull(ProcStat.parse("garbage"))
        assertNull(ProcStat.parse("1 (x) S 1 2"))
    }

    @Test
    fun `status parsing reads sizes in bytes`() {
        val status = ProcStatus.parse(
            """
            Name:	game
            VmHWM:	  20480 kB
            VmRSS:	  10240 kB
            RssAnon:	   6144 kB
            RssFile:	   4096 kB
            VmSwap:	      0 kB
            Threads:	12
            voluntary_ctxt_switches:	100
            nonvoluntary_ctxt_switches:	5
            """.trimIndent(),
        )
        assertEquals(10L shl 20, status.rssBytes)
        assertEquals(20L shl 20, status.peakRssBytes)
        assertEquals(6L shl 20, status.anonBytes)
        assertEquals(4L shl 20, status.fileBytes)
        assertEquals(0, status.swapBytes)
        assertEquals(12, status.threads)
        assertEquals(100, status.voluntarySwitches)
        assertEquals(5, status.involuntarySwitches)
        assertNull(ProcStatus.parse("").rssBytes)
    }

    @Test
    fun `cpu percent is relative to one core`() {
        assertEquals(100.0, CpuLoad.percentOfOneCore(100, 1_000_000_000, 100))
        assertEquals(250.0, CpuLoad.percentOfOneCore(125, 500_000_000, 100))
        assertEquals(0.0, CpuLoad.percentOfOneCore(-5, 1_000_000_000, 100))
        assertNull(CpuLoad.percentOfOneCore(10, 0, 100))
        assertEquals(1804, CpuLoad.parseFrequencyMhz("1804800\n"))
        assertNull(CpuLoad.parseFrequencyMhz("n/a"))
    }

    @Test
    fun `sampler compares samples and keeps the last one after exit`() {
        val files = HashMap<String, String>()
        var now = 0L
        val sampler = ProcessSampler(
            processDir = "/proc/42",
            read = files::get,
            list = { dir -> files.keys.filter { it.startsWith("$dir/") }.map { it.removePrefix("$dir/").substringBefore('/') }.distinct() },
            clockNanos = { now },
            ticksPerSecond = 100,
            cpuCount = 8,
            sysCpuDir = "/sys/cpu",
            hiddenThreads = setOf("nf-metrics"),
        )
        fun put(utime: Long, renderTicks: Long, rssKb: Int, switches: Int) {
            files["/proc/42/stat"] = statLine("game", utime, 0)
            files["/proc/42/status"] = "VmRSS:\t$rssKb kB\nVmHWM:\t9000 kB\nThreads:\t2\nvoluntary_ctxt_switches:\t$switches\nnonvoluntary_ctxt_switches:\t0"
            files["/proc/42/task/42/stat"] = statLine("game", utime - renderTicks, 0)
            files["/proc/42/task/43/stat"] = statLine("RenderThread", renderTicks, 0)
            files["/proc/42/task/44/stat"] = statLine("nf-metrics", utime * 2, 0)
        }
        files["/sys/cpu/cpu0/cpufreq/scaling_cur_freq"] = "600000"
        files["/sys/cpu/cpu7/cpufreq/scaling_cur_freq"] = "2400000"

        put(utime = 100, renderTicks = 20, rssKb = 4096, switches = 10)
        val first = sampler.sample()
        assertTrue(first.alive)
        assertNull(first.cpuPercent)
        assertEquals(1000, first.cpuTimeMs)
        assertEquals(listOf(600, 2400), first.coreClocksMhz)

        now = 1_000_000_000
        put(utime = 250, renderTicks = 100, rssKb = 8192, switches = 1010)
        val second = sampler.sample()
        assertEquals(150.0, second.cpuPercent)
        assertEquals(8L shl 20, second.status.rssBytes)
        assertEquals(listOf(ThreadLoad("RenderThread", 80.0), ThreadLoad("game", 70.0)), second.topThreads)
        assertEquals(1000.0, second.contextSwitchesPerSecond)
        assertEquals(0.0, second.majorFaultsPerSecond)

        files.clear()
        now = 2_000_000_000
        val gone = sampler.sample()
        assertFalse(gone.alive)
        assertEquals(9000L shl 10, gone.status.peakRssBytes)
        assertEquals(2500, gone.cpuTimeMs)
    }

    @Test
    fun `gpu probe keeps only readable files and parses each format`() {
        assertEquals(43, GpuProbe.parseLoad("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", "43 %"))
        assertEquals(25, GpuProbe.parseLoad("/sys/class/kgsl/kgsl-3d0/gpubusy", "  250000  1000000"))
        assertEquals(0, GpuProbe.parseLoad("/sys/class/kgsl/kgsl-3d0/gpubusy", "0 0"))
        assertEquals(35, GpuProbe.parseLoad("/sys/kernel/ged/hal/gpu_utilization", "35 65 0"))
        assertNull(GpuProbe.parseLoad("/sys/kernel/gpu/gpu_busy", "4000"))
        assertEquals(585, GpuProbe.parseClockMhz("585000000"))
        assertEquals(850, GpuProbe.parseClockMhz("850000"))
        assertEquals(700, GpuProbe.parseClockMhz("700"))

        var reads = 0
        val blocked = GpuProbe { reads++; null }
        assertNull(blocked.sample())
        val afterProbe = reads
        assertNull(blocked.sample())
        assertEquals(afterProbe, reads, "a blocked device is probed once")

        val adreno = GpuProbe { path ->
            when (path) {
                "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage" -> "61 %"
                "/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq" -> "585000000"
                else -> null
            }
        }
        assertEquals(GpuReading(61, 585), adreno.sample())
        assertTrue(adreno.available)
    }

    @Test
    fun `frame summary finds pacing problems`() {
        val intervals = IntArray(59) { 16_667 } + 50_000
        val summary = assertNotNull(FrameSummary.of(frames = 60, elapsedNanos = 1_000_000_000, intervalsMicros = intervals, presentMicros = 60L * 12_000))
        assertEquals(60.0, summary.fps)
        assertEquals(16.667, summary.medianMs)
        assertEquals(50.0, summary.worstMs)
        assertEquals(1, summary.slowFrames)
        assertEquals(12.0, summary.presentMs)
        assertNull(FrameSummary.of(0, 1_000_000_000, IntArray(0), null))
        assertEquals(30.0, assertNotNull(FrameSummary.of(15, 500_000_000, IntArray(0), null)).fps)
    }

    @Test
    fun `frame tracker summarizes only the frames since the last update`() {
        val tracker = FrameTracker()
        assertNull(tracker.update(FrameCounters(100, 0, IntArray(4) { 10_000 }), nowNanos = 0))
        val summary = assertNotNull(tracker.update(FrameCounters(102, 4_000, intArrayOf(10_000, 10_000, 16_000, 40_000)), nowNanos = 500_000_000))
        assertEquals(4.0, summary.fps)
        assertEquals(28.0, summary.averageMs)
        assertEquals(40.0, summary.worstMs)
        assertEquals(2.0, summary.presentMs)
        assertNull(tracker.update(FrameCounters(102, 4_000, IntArray(4)), nowNanos = 1_000_000_000), "no new frame")
        val many = assertNotNull(tracker.update(FrameCounters(1102, 4_000, IntArray(4) { 1000 }), nowNanos = 2_000_000_000))
        assertEquals(1000.0, many.fps)
        assertEquals(1.0, many.worstMs)
    }

    @Test
    fun `text leaves unknown values out`() {
        val process = ProcessSample(
            alive = true,
            cpuPercent = 250.0,
            cpuCount = 8,
            cpuTimeMs = 1240,
            status = ProcStatus(rssBytes = 150L shl 20, peakRssBytes = 160L shl 20, anonBytes = 90L shl 20, threads = 23),
            topThreads = listOf(ThreadLoad("SDLThread", 74.6)),
            majorFaultsPerSecond = 0.0,
            contextSwitchesPerSecond = 1234.0,
            coreClocksMhz = listOf(600, 2400),
        )
        val frames = FrameSummary(59.8, 16.7, 16.6, 33.1, 2, 11.9)
        val device = DeviceReading(batteryCelsius = 34.1, thermal = ThermalLevel.LIGHT, systemAvailableBytes = 2_300L shl 20, graphicsBytes = 37L shl 20)
        val lines = MetricsText.lines(process, frames, gpu = null, device = device, framesExpected = true)
        assertEquals(
            listOf(
                "FPS 59.8 · 16.7 ms · worst 33.1 · 2 slow",
                "Swap wait 11.9 ms",
                "CPU 250% (2.5 of 8 cores) · 0.6–2.4 GHz",
                "RAM 150 MB (peak 160 MB) · heap 90.0 MB",
                "GPU mem 37.0 MB · free 2.25 GB",
                "Threads 23 · 1.2k ctx/s",
                "Top SDLThread 74%",
                "Battery 34.1 °C · thermal light",
            ),
            lines,
        )
        // Long enough for every value, short enough for a phone in portrait.
        val worst = process.copy(
            topThreads = listOf(ThreadLoad("VeryLongThread1", 100.0), ThreadLoad("VeryLongThread2", 100.0)),
            status = process.status.copy(rssBytes = 1023L shl 20, peakRssBytes = 1023L shl 20, swapBytes = 999L shl 20),
            majorFaultsPerSecond = 1500.0,
        )
        val all = MetricsText.lines(worst, FrameSummary(120.0, 100.0, 100.0, 999.9, 99, 99.9), GpuReading(100, 1000), device.copy(batteryWatts = 12.3, nativeHeapBytes = 999L shl 20), true)
        assertTrue(all.all { it.length <= 48 }, all.filter { it.length > 48 }.toString())

        assertEquals("FPS – (no frames presented)", MetricsText.lines(process, null, null, null, framesExpected = true).first())
        assertEquals("Swap wait 11.9 ms · GPU 43% 585 MHz", MetricsText.gpuLine(frames, GpuReading(43, 585)))
        assertEquals("GPU 43%", MetricsText.gpuLine(null, GpuReading(43, null)))
        assertNull(MetricsText.gpuLine(null, GpuReading(null, null)))

        assertEquals("CPU 250% · RAM 150 MB (peak 160 MB) · 23 threads · 01:05", MetricsText.consoleSummary(process, 65_000))
        assertEquals("Exited · CPU time 1.24 s · peak RAM 160 MB · 1:00:00", MetricsText.consoleSummary(process.copy(alive = false), 3_600_000))
        assertEquals("820 KB", MetricsText.bytes(820L shl 10))
        assertEquals("1.50 GB", MetricsText.bytes(3L shl 29))
    }

    @Test
    fun `wrap breaks wide lines at separators and keeps narrow ones`() {
        val measure = { text: String -> text.length.toFloat() }
        val lines = listOf("FPS 60", "Threads 23 · SDLThread 74% · RenderThread 6% · 1.8k ctx/s", "x".repeat(25))
        val wrapped = MetricsText.wrap(lines, maxWidth = 30f, measure = measure)
        assertEquals(
            listOf(
                "FPS 60" to 0,
                "Threads 23 · SDLThread 74%" to 1,
                "  RenderThread 6% · 1.8k ctx/s" to 1,
                "x".repeat(25) to 2,
            ),
            wrapped,
        )
        assertTrue(wrapped.all { measure(it.first) <= 30f })

        val long = MetricsText.wrap(listOf("a".repeat(25)), maxWidth = 10f, measure = measure)
        assertTrue(long.all { measure(it.first) <= 10f }, long.toString())
        assertEquals("a".repeat(25), long.joinToString("") { it.first.trim() })
    }

    @Test
    fun `compact line prefers frames`() {
        val process = ProcessSample(true, 87.0, 8, 0, ProcStatus(rssBytes = 146L shl 20), emptyList(), null, null, emptyList())
        assertEquals("FPS 59 · 16.9 ms", MetricsText.compact(process, FrameSummary(59.2, 16.9, 16.7, 20.0, 0, null)))
        assertEquals("CPU 87% · 146 MB", MetricsText.compact(process, null))
    }
}
