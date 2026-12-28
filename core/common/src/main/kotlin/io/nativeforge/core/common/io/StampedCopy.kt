package io.nativeforge.core.common.io

import java.io.File
import java.io.IOException
import java.io.InputStream

/**
 * A file copied out of something that changes only now and then, such as an asset of the installed app: made once for
 * each stamp, as `<name>-<stamp>.<extension>` in [folder]. The stamp has to change whenever the original may have.
 */
class StampedCopy(private val folder: File, private val name: String, private val extension: String) {

    /**
     * The copy for [stamp]; [open] is only called when there is none yet, and copies for other stamps are deleted then.
     *
     * The copy goes to a temporary file that is renamed when complete: one cut short (full storage, the app killed)
     * would otherwise be taken for the whole file from then on.
     */
    @Synchronized
    fun get(stamp: String, open: () -> InputStream): File {
        val target = File(folder, "$name-$stamp.$extension")
        if (target.isFile) return target
        val partial = File(target.path + ".part")
        try {
            open().use { input -> partial.outputStream().use { input.copyTo(it) } }
            if (!partial.renameTo(target)) throw IOException("Could not write ${target.name}")
        } finally {
            partial.delete()
        }
        folder.listFiles { file -> file != target && file.name.startsWith("$name-") && file.extension == extension }
            ?.forEach { it.delete() }
        return target
    }
}
