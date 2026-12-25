package io.nativeforge.core.toolchain

import java.io.File

/**
 * Makes CMake and ccache start on phones with 16 KB memory pages.
 *
 * Both need `libandroid-spawn.so`, which Termux still links for 4 KB pages: there Android's linker
 * refuses it ("program alignment (4096) cannot be smaller than system page size (16384)"). The
 * app carries the same library, built from Termux's source for 16 KB pages (see feature/exec),
 * and [update] puts it in place of the installed one. A later package that is ready is kept.
 */
internal object SpawnLibrary {
    const val NAME = "libandroid-spawn.so"

    /** Replaces the library in [libDir] when it is not ready and the one in [nativeLibraries] is. */
    fun update(libDir: File, nativeLibraries: File?): Boolean {
        val installed = File(libDir, NAME)
        val ours = File(nativeLibraries ?: return false, NAME)
        if (ElfPageAlignment.isReady(installed) != false || ElfPageAlignment.isReady(ours) != true) return false
        // Renamed over it: a running tool keeps the old file, and a full disk leaves it whole.
        val temporary = File.createTempFile(".$NAME", ".new", libDir)
        try {
            ours.copyTo(temporary, overwrite = true)
            return temporary.renameTo(installed)
        } finally {
            temporary.delete()
        }
    }
}
