package io.nativeforge.app.ui.progress

import android.os.SystemClock
import io.nativeforge.app.R
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallProgress
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.model.TransferRate

/**
 * Words the events of one package install for the screen: the step, the packages being
 * downloaded and unpacked with their versions, bytes, speed and time left. Shared by the
 * toolchain banner, the Packages screen, builds and exports.
 *
 * @param startedAt when the action began, for its running time.
 * @param clock milliseconds that only move forward.
 */
class InstallNarrator(
    private val strings: AppStrings,
    private val startedAt: Long? = null,
    private val clock: () -> Long = SystemClock::elapsedRealtime,
) {
    private var progress = InstallProgress()
    private val rate = TransferRate()
    private var title = ""

    /** What to show after [event]; null for the events that end an install, which the caller words. */
    fun after(event: InstallEvent): TaskStatus? {
        progress = progress.after(event)
        when (event) {
            is InstallEvent.Preparing -> title = event.message
            is InstallEvent.Resolved -> title = strings.plural(R.plurals.toolchain_installing_packages, progress.packages, progress.packages)
            is InstallEvent.Downloading -> rate.add(progress.downloadedBytes, clock())
            is InstallEvent.Extracting -> title = strings.get(R.string.toolchain_installing_package, event.pkg.name, progress.installed + 1, progress.packages)
            is InstallEvent.Unpacking, is InstallEvent.Installed -> Unit
            is InstallEvent.Failed, InstallEvent.Completed -> return null
        }
        return TaskStatus(title, details().joinToString("\n").ifEmpty { null }, progress.fraction, startedAt)
    }

    private fun details(): List<String> = listOfNotNull(
        transferred(),
        progress.downloading.takeIf { it.isNotEmpty() }?.let { strings.get(R.string.progress_downloading, it.joinToString(transform = ::label)) },
        progress.unpacking?.let { strings.get(R.string.progress_unpacking, label(it), (progress.unpackedFraction * 100).toInt()) },
    )

    /** "42 MB of 170 MB · 3.1 MB/s · 0:41 left", while archives are still coming. */
    private fun transferred(): String? {
        val left = progress.totalBytes - progress.downloadedBytes
        if (progress.totalBytes <= 0 || left <= 0) return null
        return listOfNotNull(
            strings.get(R.string.toolchain_downloaded, strings.fileSize(progress.downloadedBytes), strings.fileSize(progress.totalBytes)),
            rate.bytesPerSecond?.let { strings.get(R.string.progress_speed, strings.fileSize(it)) },
            rate.secondsLeft(left)?.let { strings.get(R.string.progress_time_left, strings.duration(it)) },
        ).joinToString(" · ")
    }

    private fun label(pkg: PackageInfo) = "${pkg.name} ${pkg.version}"
}
