package io.nativeforge.core.common.metrics

/** GPU load and clock, when the device lets apps read them. */
data class GpuReading(val loadPercent: Int?, val clockMhz: Int?)

/**
 * Android has no public API for GPU load. Some kernels expose it in sysfs and some SELinux
 * policies let apps read it (mostly older Qualcomm Adreno and MediaTek phones); most recent
 * phones block it. The probe tries the known files once and keeps only the readable ones,
 * so a device that blocks them costs nothing after the first sample.
 */
class GpuProbe(private val read: (String) -> String?) {

    private var loadPath: String? = null
    private var clockPath: String? = null
    private var probed = false

    /** Whether any GPU file was readable (known only after the first [sample]). */
    val available: Boolean get() = loadPath != null || clockPath != null

    fun sample(): GpuReading? {
        if (!probed) {
            probed = true
            loadPath = LOAD_FILES.firstOrNull { path -> read(path)?.let { parseLoad(path, it) } != null }
            clockPath = CLOCK_FILES.firstOrNull { path -> read(path)?.let(::parseClockMhz) != null }
        }
        if (!available) return null
        val load = loadPath?.let { path -> read(path)?.let { parseLoad(path, it) } }
        val clock = clockPath?.let { path -> read(path)?.let(::parseClockMhz) }
        return GpuReading(load, clock)
    }

    companion object {
        val LOAD_FILES = listOf(
            "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", // Adreno: "43 %"
            "/sys/class/kgsl/kgsl-3d0/gpubusy", // Adreno: "busy total" of the last window
            "/sys/kernel/gpu/gpu_busy", // Pixel, some Exynos/MediaTek: "43 %"
            "/sys/kernel/ged/hal/gpu_utilization", // MediaTek: "loading idle block"
            "/sys/class/misc/mali0/device/utilization", // Mali: percent
            "/sys/devices/platform/gpusysfs/gpu_busy", // older Exynos
        )

        val CLOCK_FILES = listOf(
            "/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq", // Hz
            "/sys/class/kgsl/kgsl-3d0/gpuclk", // Hz
            "/sys/kernel/gpu/gpu_clock", // MHz or kHz, by kernel
            "/sys/class/misc/mali0/device/clock", // kHz or Hz
        )

        /** A load file's text as a percentage 0..100, or null if it does not look like one. */
        fun parseLoad(path: String, text: String): Int? {
            val numbers = Regex("\\d+").findAll(text).map { it.value.toLongOrNull() }.toList()
            val percent = if (path.endsWith("/gpubusy")) {
                val busy = numbers.getOrNull(0) ?: return null
                val total = numbers.getOrNull(1) ?: return null
                if (total <= 0) 0 else busy * 100 / total
            } else {
                numbers.firstOrNull() ?: return null
            }
            return percent.takeIf { it in 0..100 }?.toInt()
        }

        /** A clock file's value as MHz, guessing the unit from its size (Hz, kHz or MHz). */
        fun parseClockMhz(text: String): Int? {
            val value = Regex("\\d+").find(text)?.value?.toLongOrNull()?.takeIf { it > 0 } ?: return null
            return when {
                value >= 10_000_000 -> value / 1_000_000
                value >= 10_000 -> value / 1000
                else -> value
            }.toInt()
        }
    }
}
