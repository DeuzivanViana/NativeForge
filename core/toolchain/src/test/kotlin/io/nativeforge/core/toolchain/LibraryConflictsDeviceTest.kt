package io.nativeforge.core.toolchain

import org.junit.Assume.assumeTrue
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals

/**
 * [LibraryConflicts] on the libraries of a real device. The emulator smoke test
 * (.github/scripts/install-smoke.sh) copies the libraries that the prefix and the system share a
 * name with into `$NF_DEVICE_LIBS/prefix` and `$NF_DEVICE_LIBS/system`, runs this test and
 * builds a Meson project with the preloads it writes to `system-first.txt`. Skipped elsewhere.
 */
class LibraryConflictsDeviceTest {

    @Test
    fun `of the names Termux shares with Android only liblzma is loaded from the system first`() {
        val dir = System.getenv("NF_DEVICE_LIBS")?.let(::File)
        assumeTrue("NF_DEVICE_LIBS is not set", dir != null)
        val found = LibraryConflicts(File(dir, "prefix"), File(dir, "system")).systemFirst()
        File(dir, "system-first.txt").writeText(found.joinToString("\n"))
        // OpenSSL, zlib, libxml2, expat... export the same functions as Android's copies, and
        // Termux's libcurl and libjsoncpp are loaded by their file names: all stay Termux's.
        assertEquals(listOf("liblzma.so"), found)
    }
}
