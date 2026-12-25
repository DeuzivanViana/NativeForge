package io.nativeforge.core.packages.model

/**
 * How far an install got, folded from its [InstallEvent]s with [after], for a progress bar.
 * Archives download several at a time while earlier ones are extracted, so the bar counts
 * both: downloaded bytes for one half and unpacked packages, weighted by size, for the other
 * (clang alone is a third of the toolchain). When the index gives no size for some package,
 * only the number of installed packages counts.
 */
data class InstallProgress(
    val packages: Int = 0,
    val installed: Int = 0,
    /** Sum of the announced archive sizes; 0 when the plan is unknown or a size is missing. */
    val totalBytes: Long = 0,
    /** Packages whose archives are being downloaded now, in the order they started. */
    val downloading: List<PackageInfo> = emptyList(),
    /** The package being unpacked, and how much of its archive is done (0..1). */
    val unpacking: PackageInfo? = null,
    val unpackedFraction: Float = 0f,
    private val readByPackage: Map<String, Long> = emptyMap(),
    private val sizes: Map<String, Long> = emptyMap(),
    private val installedBytes: Long = 0,
) {
    /** Bytes downloaded so far, each package counted up to its announced size. */
    val downloadedBytes: Long get() = readByPackage.entries.sumOf { (name, read) -> sizes[name]?.let { minOf(read, it) } ?: 0L }

    /** 0..1 once the plan is known; null before. */
    val fraction: Float?
        get() {
            if (packages == 0) return null
            if (totalBytes <= 0) return minOf((installed + unpackedFraction) / packages, 1f)
            val unpacked = installedBytes + unpackedFraction * (unpacking?.let { sizes[it.name] } ?: 0L)
            return minOf((downloadedBytes.toFloat() + unpacked) / totalBytes / 2, 1f)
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
        is InstallEvent.Downloading -> {
            val others = downloading.filterNot { it.name == event.pkg.name }
            val done = event.totalBytes != null && event.bytesRead >= event.totalBytes
            copy(
                readByPackage = readByPackage + (event.pkg.name to event.bytesRead),
                downloading = when {
                    done -> others
                    others.size == downloading.size -> downloading + event.pkg
                    else -> downloading
                },
            )
        }
        is InstallEvent.Extracting -> copy(unpacking = event.pkg, unpackedFraction = 0f)
        is InstallEvent.Unpacking ->
            // A late report of the previous package must not move the current one.
            if (event.pkg.name != unpacking?.name || event.totalBytes <= 0) this
            else copy(unpackedFraction = (event.bytesRead.toFloat() / event.totalBytes).coerceIn(0f, 1f))
        is InstallEvent.Installed -> copy(
            installed = minOf(installed + 1, packages),
            installedBytes = installedBytes + (sizes[event.pkg.name] ?: 0L),
            unpacking = null,
            unpackedFraction = 0f,
        )
        else -> this
    }
}
