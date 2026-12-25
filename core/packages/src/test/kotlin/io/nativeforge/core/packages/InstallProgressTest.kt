package io.nativeforge.core.packages

import io.nativeforge.core.common.NfError
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallProgress
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class InstallProgressTest {

    private fun pkg(name: String, size: Long?) = PackageInfo(
        name = name, version = "1", architecture = "aarch64", downloadUrl = "https://example.invalid/$name",
        format = ArchiveFormat.DEB, target = InstallTarget.PREFIX, sizeBytes = size,
    )

    private val clang = pkg("clang", 80)
    private val make = pkg("make", 20)

    @Test
    fun `nothing is known before the plan`() {
        val progress = InstallProgress().after(InstallEvent.Preparing("Downloading the package lists…"))
        assertNull(progress.fraction)
        assertEquals(0, progress.totalBytes)
    }

    @Test
    fun `downloads and installs each count for half of the bar, by size`() {
        var progress = InstallProgress().after(InstallEvent.Resolved(listOf(clang, make)))
        assertEquals(0f, progress.fraction)
        assertEquals(100L, progress.totalBytes)

        progress = progress.after(InstallEvent.Downloading(clang, 40, 80))
        assertEquals(40L, progress.downloadedBytes)
        assertEquals(0.2f, progress.fraction)

        // A later report replaces the earlier one of the same package, it does not add to it.
        progress = progress.after(InstallEvent.Downloading(clang, 80, 80)).after(InstallEvent.Downloading(make, 20, 20))
        assertEquals(100L, progress.downloadedBytes)
        assertEquals(0.5f, progress.fraction)

        progress = progress.after(InstallEvent.Installed(clang))
        assertEquals(1, progress.installed)
        assertEquals(0.9f, progress.fraction)
        assertEquals(1f, progress.after(InstallEvent.Installed(make)).fraction)
    }

    @Test
    fun `without sizes in the index the installed packages give the progress`() {
        val a = pkg("a", null)
        val b = pkg("b", null)
        val progress = InstallProgress()
            .after(InstallEvent.Resolved(listOf(a, b)))
            .after(InstallEvent.Downloading(a, 1_000, null))
            .after(InstallEvent.Installed(a))
        assertEquals(0L, progress.totalBytes)
        assertEquals(0.5f, progress.fraction)
    }

    @Test
    fun `unpacking a big package moves the bar`() {
        val start = InstallProgress()
            .after(InstallEvent.Resolved(listOf(clang, make)))
            .after(InstallEvent.Downloading(clang, 80, 80))
            .after(InstallEvent.Downloading(make, 20, 20))
            .after(InstallEvent.Extracting(clang))
        assertEquals(0.5f, start.fraction)
        val half = start.after(InstallEvent.Unpacking(clang, 40, 80))
        assertEquals(clang, half.unpacking)
        assertEquals(0.5f, half.unpackedFraction)
        assertEquals(0.7f, half.fraction)
        // Reports are sent without waiting, so one may come after the next package started.
        val next = half.after(InstallEvent.Installed(clang)).after(InstallEvent.Extracting(make)).after(InstallEvent.Unpacking(clang, 80, 80))
        assertEquals(0f, next.unpackedFraction)
        assertEquals(0.9f, next.fraction)
    }

    @Test
    fun `the archives being downloaded are known`() {
        var progress = InstallProgress().after(InstallEvent.Resolved(listOf(clang, make)))
        progress = progress.after(InstallEvent.Downloading(clang, 0, 80)).after(InstallEvent.Downloading(make, 0, 20))
        progress = progress.after(InstallEvent.Downloading(clang, 40, 80))
        assertEquals(listOf(clang, make), progress.downloading)
        assertEquals(listOf(make), progress.after(InstallEvent.Downloading(clang, 80, 80)).downloading)
    }

    @Test
    fun `a byte count past the announced size never shows more than the whole`() {
        val progress = InstallProgress()
            .after(InstallEvent.Resolved(listOf(make)))
            .after(InstallEvent.Downloading(make, 50, 50))
            .after(InstallEvent.Failed(NfError.Io("x")))
        assertEquals(20L, progress.downloadedBytes)
        assertEquals(0.5f, progress.fraction)
    }
}
