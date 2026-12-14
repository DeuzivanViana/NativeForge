package io.nativeforge.core.packages.model

/**
 * How far an install got, folded from its [InstallEvent]s with [after], for a progress bar.
 * Archives download several at a time while earlier ones are extracted, so the bar counts
 * both: downloaded bytes for one half and installed packages for the other. When the index
 * gives no size for some package, only installed packages count.
 */
data class InstallProgress(
    val packages: Int = 0,
    val installed: Int = 0,
    /** Sum of the announced archive sizes; 0 when the plan is unknown or a size is missing. */
    val totalBytes: Long = 0,
    private val readByPackage: Map<String, Long> = emptyMap(),
    private val sizes: Map<String, Long> = emptyMap(),
) {
    /** Bytes downloaded so far, each package counted up to its announced size. */
    val downloadedBytes: Long get() = readByPackage.entries.sumOf { (name, read) -> sizes[name]?.let { minOf(read, it) } ?: 0L }

    /** 0..1 once the plan is known; null before. */
    val fraction: Float?
        get() {
            if (packages == 0) return null
            val installs = installed.toFloat() / packages
            if (totalBytes <= 0) return installs
            return (downloadedBytes.toFloat() / totalBytes + installs) / 2
        }

    fun after(event: InstallEvent): InstallProgress = when (event) {
        is InstallEvent.Resolved -> {
            val known = event.packages.mapNotNull { pkg -> pkg.sizeBytes?.takeIf { it > 0 }?.let { pkg.name to it } }.toMap()
            InstallProgress(
                packages = event.packages.size,
                totalBytes = if (known.size == event.packages.size) known.values.sum() else 0,
                sizes = known,
            )
        }
        is InstallEvent.Downloading -> copy(readByPackage = readByPackage + (event.pkg.name to event.bytesRead))
        is InstallEvent.Installed -> copy(installed = minOf(installed + 1, packages))
        else -> this
    }
}
