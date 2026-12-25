package io.nativeforge.app.ui.progress

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class InstallNarratorTest {
    private var now = 0L
    private val narrator = InstallNarrator(AppStrings(ApplicationProvider.getApplicationContext()), startedAt = 5, clock = { now })

    private fun pkg(name: String, version: String, size: Long) = PackageInfo(
        name = name, version = version, architecture = "aarch64", downloadUrl = "https://example.invalid/$name",
        format = ArchiveFormat.DEB, target = InstallTarget.PREFIX, sizeBytes = size,
    )

    private val clang = pkg("clang", "19.1.7", 80_000_000)
    private val make = pkg("make", "4.4.1", 20_000_000)

    @Test
    fun `a download shows bytes, speed, time left and the packages`() {
        assertEquals(TaskStatus("Downloading the package lists…", startedAt = 5), narrator.after(InstallEvent.Preparing("Downloading the package lists…")))
        narrator.after(InstallEvent.Resolved(listOf(clang, make)))
        narrator.after(InstallEvent.Downloading(clang, 0, 80_000_000))
        narrator.after(InstallEvent.Downloading(make, 0, 20_000_000))
        now = 2_000
        val status = assertNotNull(narrator.after(InstallEvent.Downloading(clang, 20_000_000, 80_000_000)))
        assertEquals("Installing 2 packages…", status.title)
        assertEquals("Downloaded 20 MB of 100 MB · 10 MB/s · 00:08 left\n↓ clang 19.1.7, make 4.4.1", status.detail)
        assertEquals(0.1f, status.progress)
    }

    @Test
    fun `unpacking shows the package and how far it got`() {
        narrator.after(InstallEvent.Resolved(listOf(clang)))
        narrator.after(InstallEvent.Downloading(clang, 80_000_000, 80_000_000))
        narrator.after(InstallEvent.Extracting(clang))
        val status = assertNotNull(narrator.after(InstallEvent.Unpacking(clang, 36_000_000, 80_000_000)))
        assertEquals("Installing clang (1 of 1)…", status.title)
        assertEquals("Unpacking clang 19.1.7: 45%", status.detail)
        assertNull(narrator.after(InstallEvent.Completed), "the caller says how it ended")
    }
}
