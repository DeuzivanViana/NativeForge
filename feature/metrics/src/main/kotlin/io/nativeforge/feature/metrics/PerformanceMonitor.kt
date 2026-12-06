package io.nativeforge.feature.metrics

import android.app.ActivityManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Build
import android.os.Debug
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.PowerManager
import android.os.Process
import android.os.SystemClock
import android.system.Os
import android.system.OsConstants
import io.nativeforge.core.common.ThermalLevel
import io.nativeforge.core.common.metrics.DeviceReading
import io.nativeforge.core.common.metrics.FrameCounters
import io.nativeforge.core.common.metrics.FrameSummary
import io.nativeforge.core.common.metrics.FrameTracker
import io.nativeforge.core.common.metrics.GpuProbe
import io.nativeforge.core.common.metrics.GpuReading
import io.nativeforge.core.common.metrics.ProcessSample
import io.nativeforge.core.common.metrics.ProcessSampler
import java.io.File
import kotlin.math.abs

/** One overlay refresh. */
class MetricsUpdate(
    val process: ProcessSample,
    val frames: FrameSummary?,
    /** Time between the newest frames in microseconds, oldest first, for the graph. */
    val frameHistoryMicros: IntArray?,
    val gpu: GpuReading?,
    val device: DeviceReading?,
    /** Time since the program started (until it exited, for a console program). */
    val runMillis: Long,
)

/**
 * Samples a running program about once a second on a background thread and hands each
 * [MetricsUpdate] to [listener] on the main thread. Nothing runs between samples, and
 * nothing at all while stopped: hosts call [start] when shown and [stop] when hidden.
 *
 * @param pid the console program's process id (0 before it started, -1 after it exited),
 *   or null for the current process (graphical programs run inside the runner's process).
 * @param frameCounters reads the native frame counter, or null when the program draws no frames.
 */
class PerformanceMonitor(
    context: Context,
    private val pid: (() -> Int)? = null,
    private val frameCounters: (() -> FrameCounters?)? = null,
    private val intervalMillis: Long = 1000,
    private val listener: (MetricsUpdate) -> Unit,
) {
    private val appContext = context.applicationContext
    private val main = Handler(Looper.getMainLooper())
    private val ticksPerSecond = runCatching { Os.sysconf(OsConstants._SC_CLK_TCK) }.getOrDefault(100L).coerceAtLeast(1)
    private val cpuCount = Runtime.getRuntime().availableProcessors()
    private val frameTracker = FrameTracker()
    private val gpu = GpuProbe(::readFile)
    private var sampler: ProcessSampler? = null
    private var startedAt = 0L
    private var exitedAfter: Long? = null
    private var samples = 0L
    private var slowReading = DeviceReading()
    private var thread: HandlerThread? = null
    private var worker: Handler? = null

    private val tick = object : Runnable {
        override fun run() {
            val update = runCatching(::sample).getOrNull()
            if (update != null) main.post { listener(update) }
            // A console program that exited gets one final reading, then sampling ends.
            if (exitedAfter == null) worker?.postDelayed(this, intervalMillis)
        }
    }

    fun start() {
        if (thread != null) return
        val started = HandlerThread(THREAD_NAME, Process.THREAD_PRIORITY_BACKGROUND).apply { start() }
        thread = started
        worker = Handler(started.looper).apply { post(tick) }
    }

    fun stop() {
        worker?.removeCallbacksAndMessages(null)
        thread?.quitSafely()
        thread = null
        worker = null
    }

    private fun sample(): MetricsUpdate? {
        val target = currentSampler() ?: return null
        val now = SystemClock.elapsedRealtimeNanos()
        // A console program's id is -1 once it exited, and the number may be reused soon:
        // keep its last reading instead of reading whatever process has it now.
        val exited = pid != null && pid.invoke() <= 0
        val process = if (exited) target.ended() else target.sample()
        if (pid != null && !process.alive && exitedAfter == null) exitedAfter = runMillis(now)
        val counters = frameCounters?.invoke()
        val frames = counters?.let { frameTracker.update(it, now) }
        if (samples++ % SLOW_EVERY == 0L) slowReading = slowDeviceReading()
        return MetricsUpdate(
            process = process,
            frames = frames,
            frameHistoryMicros = counters?.newestIntervalsMicros?.takeLast(GRAPH_FRAMES),
            gpu = if (pid == null) gpu.sample() else null,
            device = fastDeviceReading(),
            runMillis = exitedAfter ?: runMillis(now),
        )
    }

    private fun runMillis(nowNanos: Long) = (nowNanos - startedAt) / 1_000_000

    /** The sampler for the program; for a console program, once it has a process id. */
    private fun currentSampler(): ProcessSampler? {
        sampler?.let { return it }
        val dir = when (val id = pid?.invoke()) {
            null -> "/proc/self"
            else -> if (id > 0) "/proc/$id" else return null
        }
        startedAt = SystemClock.elapsedRealtimeNanos()
        return ProcessSampler(
            processDir = dir,
            read = ::readFile,
            list = { path -> File(path).list()?.toList() },
            clockNanos = SystemClock::elapsedRealtimeNanos,
            ticksPerSecond = ticksPerSecond,
            cpuCount = cpuCount,
            hiddenThreads = setOf(THREAD_NAME),
        ).also { sampler = it }
    }

    /** Readings cheap enough for every sample. */
    private fun fastDeviceReading(): DeviceReading {
        val battery = runCatching { appContext.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED)) }.getOrNull()
        val celsius = battery?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Int.MIN_VALUE)?.takeIf { it != Int.MIN_VALUE }?.div(10.0)
        val charging = battery?.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0)?.let { it != 0 } ?: false
        val millivolts = battery?.getIntExtra(BatteryManager.EXTRA_VOLTAGE, 0) ?: 0
        val watts = if (charging || millivolts <= 0) null else batteryAmps()?.let { it * millivolts / 1000.0 }
        val thermal = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            runCatching { ThermalLevel.fromAndroidStatus(appContext.getSystemService(PowerManager::class.java).currentThermalStatus) }.getOrNull()
        } else {
            null
        }
        return slowReading.copy(
            batteryCelsius = celsius,
            batteryWatts = watts,
            thermal = thermal,
            // malloc's count, cheap; only meaningful for the runner's own process.
            nativeHeapBytes = if (pid == null) Debug.getNativeHeapAllocatedSize() else null,
        )
    }

    /**
     * Readings that take longer (a binder call, and for the runner's process a walk of its
     * memory maps for the graphics memory), taken every few samples.
     */
    private fun slowDeviceReading(): DeviceReading {
        val available = runCatching {
            val info = ActivityManager.MemoryInfo()
            appContext.getSystemService(ActivityManager::class.java).getMemoryInfo(info)
            info.availMem
        }.getOrNull()
        val graphics = if (pid == null) {
            runCatching {
                val info = Debug.MemoryInfo()
                Debug.getMemoryInfo(info)
                info.getMemoryStat("summary.graphics")?.toLongOrNull()?.times(1024)
            }.getOrNull()
        } else {
            null
        }
        return DeviceReading(systemAvailableBytes = available, graphicsBytes = graphics)
    }

    /** Battery current in amperes while discharging; vendors report µA (most) or mA, with either sign. */
    private fun batteryAmps(): Double? {
        val manager = appContext.getSystemService(BatteryManager::class.java) ?: return null
        val raw = manager.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW)
        if (raw == 0 || raw == Int.MIN_VALUE) return null
        val value = abs(raw.toDouble())
        return if (value < 20_000) value / 1000.0 else value / 1_000_000.0
    }

    private companion object {
        const val THREAD_NAME = "nf-metrics"
        const val GRAPH_FRAMES = 120
        const val SLOW_EVERY = 5L

        fun readFile(path: String): String? = runCatching { File(path).readText() }.getOrNull()

        fun IntArray.takeLast(n: Int): IntArray = if (size <= n) this else copyOfRange(size - n, size)
    }
}
