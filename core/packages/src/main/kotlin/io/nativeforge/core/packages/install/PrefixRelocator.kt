package io.nativeforge.core.packages.install

import java.io.File
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.Paths

/**
 * Rewrites a hard-coded install prefix inside text files (shell scripts,
 * pkg-config `.pc` files, CMake package configs...) and in the targets of
 * absolute symbolic links. Binary files are left untouched because their
 * string tables cannot change length; binaries are handled through
 * environment variables instead.
 *
 * Links matter as much as text: a link to Termux's own folder (for example a
 * certificate bundle linked to Termux's `etc/tls/cert.pem`) fails with
 * "Permission denied" when the Termux app is installed too, because that
 * folder then exists but belongs to another app.
 */
class PrefixRelocator(
    private val oldPrefix: String,
    private val newPrefix: String,
    private val maxFileSize: Long = 4L * 1024 * 1024,
) {

    /** @return number of files rewritten. */
    fun relocate(root: File, relativePaths: List<String>): Int {
        if (oldPrefix == newPrefix) return 0
        val needle = oldPrefix.toByteArray()
        var rewritten = relinkAll(root, relativePaths)
        relativePaths.asSequence()
            .map { File(root, it) }
            .filter { it.isFile && !Files.isSymbolicLink(it.toPath()) && it.length() <= maxFileSize }
            .forEach { file ->
                val bytes = file.readBytes()
                if (isText(bytes) && bytes.containsSequence(needle)) {
                    file.writeText(bytes.decodeToString().replace(oldPrefix, newPrefix))
                    rewritten++
                }
            }
        return rewritten
    }

    /**
     * Points every absolute link in [relativePaths] whose target is inside [oldPrefix] at the
     * same place under [newPrefix]. Relative links and links elsewhere are left alone.
     * @return number of links changed.
     */
    fun relinkAll(root: File, relativePaths: List<String>): Int {
        if (oldPrefix == newPrefix) return 0
        return relativePaths.count { relink(File(root, it).toPath()) }
    }

    private fun relink(path: Path): Boolean {
        if (!Files.isSymbolicLink(path)) return false
        val target = runCatching { Files.readSymbolicLink(path).toString() }.getOrNull() ?: return false
        val relocated = when {
            target == oldPrefix -> newPrefix
            target.startsWith("$oldPrefix/") -> newPrefix + target.substring(oldPrefix.length)
            else -> return false
        }
        return runCatching {
            Files.delete(path)
            Files.createSymbolicLink(path, Paths.get(relocated))
        }.isSuccess
    }

    private fun isText(bytes: ByteArray): Boolean {
        val sample = minOf(bytes.size, 8192)
        if (sample >= 4 && bytes[0] == 0x7F.toByte() && bytes[1] == 'E'.code.toByte()) return false
        for (i in 0 until sample) if (bytes[i] == 0.toByte()) return false
        return true
    }

    private fun ByteArray.containsSequence(needle: ByteArray): Boolean {
        if (needle.isEmpty() || needle.size > size) return false
        outer@ for (i in 0..size - needle.size) {
            for (j in needle.indices) if (this[i + j] != needle[j]) continue@outer
            return true
        }
        return false
    }
}
