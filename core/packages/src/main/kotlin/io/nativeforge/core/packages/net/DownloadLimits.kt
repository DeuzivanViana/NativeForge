package io.nativeforge.core.packages.net

/** How much of a package archive is downloaded, and how often its progress is reported. */
object DownloadLimits {

    /**
     * Limit for an archive without a size in its index. Termux's largest packages (clang, the
     * NDK sysroot) are around 100 MB, the bundled libraries a few MB.
     */
    const val UNKNOWN_SIZE_LIMIT: Long = 1024L * 1024 * 1024

    /** Room over the announced size, for indexes (user repositories) that round their sizes. */
    private const val SLACK_BYTES: Long = 1024L * 1024

    /** Bytes reported between two progress updates when the total is unknown. */
    const val PROGRESS_STEP_UNKNOWN: Long = 256L * 1024

    /**
     * Most bytes to accept for an archive the index says is [announced] bytes long: the
     * announced size with 10% and 1 MiB of slack, or [UNKNOWN_SIZE_LIMIT] when it gives none.
     */
    fun maxArchiveBytes(announced: Long?): Long =
        if (announced == null || announced <= 0) UNKNOWN_SIZE_LIMIT else announced + announced / 10 + SLACK_BYTES

    /**
     * Decides which progress callbacks become events: about one per percent of the total (or
     * every [PROGRESS_STEP_UNKNOWN] bytes without a total), so a 100 MB download does not send
     * thousands of updates to the screen.
     */
    class ProgressThrottle(private val announced: Long?) {
        private var lastReported = 0L

        fun shouldReport(read: Long, total: Long?): Boolean {
            val size = total?.takeIf { it > 0 } ?: announced?.takeIf { it > 0 }
            val step = if (size != null) maxOf(size / 100, 1) else PROGRESS_STEP_UNKNOWN
            if (read - lastReported < step) return false
            lastReported = read
            return true
        }
    }
}
