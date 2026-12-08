package io.nativeforge.core.toolchain

import java.io.File
import java.nio.file.Files

/**
 * Rewrites Termux paths compiled into Termux's binaries that cannot be fixed from outside.
 *
 * Termux builds ninja, make and cmake with the shell path `/data/data/com.termux/files/usr/bin/sh`
 * compiled in (ninja runs every build command through it, make runs recipes with it, and
 * cmake writes it as `SHELL =` into generated Makefiles). That file does not exist outside
 * Termux, so every command fails with exit code 127 ("not found"): CMake's compiler check
 * with Ninja is the first thing to hit it. The path is replaced by
 * `/////////////////////////system/bin/sh`.
 *
 * Termux's bash has `SYS_BASHRC` set to `/data/data/com.termux/files/usr/etc/bash.bashrc` and
 * reads it in every interactive shell, even with `--rcfile`. Without Termux the file is
 * missing and bash says nothing, but when the Termux app is installed its data directory
 * exists and cannot be read by other apps, so every terminal started with
 * "bash: /data/data/com.termux/files/usr/etc/bash.bashrc: Permission denied". The path is
 * replaced by one under a directory that never exists (`/nativeforge-no-global-rc`), which bash
 * skips quietly: [ShellSetup.bashrc] already sources the relocated copy of that file.
 *
 * Strings inside binaries cannot change length, so each replacement has the original's length
 * (repeated slashes are a valid spelling of one). The tail of each path is unchanged, so any
 * other string the linker merged into it (`/bin/sh`, `sh`, `.bashrc`) still reads the same.
 */
object TermuxShellPatch {

    private class Rewrite(original: String, target: String) {
        val needle: ByteArray = original.toByteArray(Charsets.US_ASCII)
        val replacement: ByteArray = ("/".repeat(original.length - target.length) + target).toByteArray(Charsets.US_ASCII)

        init {
            require(target.length < original.length)
        }
    }

    private val SHELL = Rewrite(ToolchainLayout.TERMUX_PREFIX + "/bin/sh", "system/bin/sh")
    private val SYS_BASHRC = Rewrite(ToolchainLayout.TERMUX_PREFIX + "/etc/bash.bashrc", "nativeforge-no-global-rc/bash.bashrc")
    private val REWRITES = listOf(SHELL, SYS_BASHRC)

    /**
     * Written as the first line of stamp files. Bump it when [REWRITES] changes, so binaries
     * that were already checked (bash, before the bashrc rewrite) are read again.
     */
    private const val STAMP_HEADER = "version\t2"

    /** Largest binary inspected; cmake is the biggest file that needs it (about 15 MB). */
    private const val MAX_SIZE = 96L * 1024 * 1024

    /** What the Termux shell path becomes. */
    val replacement: String get() = SHELL.replacement.decodeToString()

    /** What bash's system-wide bashrc path becomes. */
    val bashrcReplacement: String get() = SYS_BASHRC.replacement.decodeToString()

    /**
     * Replaces every occurrence of the Termux paths that is a whole path (not followed by
     * more path characters, so `.../bin/sha256sum` is left alone). Returns the count.
     */
    fun patch(bytes: ByteArray): Int = REWRITES.sumOf { patch(bytes, it) }

    private fun patch(bytes: ByteArray, rewrite: Rewrite): Int {
        val needle = rewrite.needle
        var count = 0
        var i = 0
        val first = needle[0]
        while (i <= bytes.size - needle.size) {
            if (bytes[i] == first && matchesAt(bytes, i, needle) && !isPathChar(bytes.getOrNull(i + needle.size))) {
                rewrite.replacement.copyInto(bytes, i)
                count++
                i += needle.size
            } else {
                i++
            }
        }
        return count
    }

    private fun matchesAt(bytes: ByteArray, offset: Int, needle: ByteArray): Boolean {
        for (j in needle.indices) if (bytes[offset + j] != needle[j]) return false
        return true
    }

    private fun isPathChar(b: Byte?): Boolean {
        if (b == null) return false
        val c = b.toInt().toChar()
        return c.isLetterOrDigit() || c == '_' || c == '-' || c == '.' || c == '+' || c == '/'
    }

    /** Patches [file] if it is an ELF file that contains the path. Returns true when it changed. */
    fun patchFile(file: File): Boolean {
        if (!file.isFile || Files.isSymbolicLink(file.toPath()) || file.length() > MAX_SIZE || !isElf(file)) return false
        val bytes = file.readBytes()
        if (patch(bytes) == 0) return false
        // Write next to the original and rename, so a half-written binary is never left behind.
        val temp = File(file.parentFile, ".${file.name}.nfpatch")
        try {
            temp.writeBytes(bytes)
            temp.setExecutable(true, false)
            temp.setReadable(true, false)
            return temp.renameTo(file)
        } finally {
            // A full disk fails the write half-way: never leave a copy of cmake (15 MB) behind.
            temp.delete()
        }
    }

    /**
     * Patches every ELF file directly in [binDir]. A stamp file remembers each file's size
     * and modification time, so files are only read again after a package update.
     */
    fun patchDirectory(binDir: File, stamp: File): List<String> =
        patchFiles(
            binDir.listFiles().orEmpty().filter { it.isFile && !Files.isSymbolicLink(it.toPath()) && !it.name.startsWith(".") },
            stamp,
        )

    /** Like [patchDirectory], for chosen files (all in one directory: the stamp keys on names). */
    fun patchFiles(files: List<File>, stamp: File): List<String> {
        val lines = runCatching { stamp.readLines() }.getOrDefault(emptyList())
        val known = if (lines.firstOrNull() != STAMP_HEADER) emptyMap() else lines.drop(1)
            .mapNotNull { line -> line.split('\t').takeIf { it.size == 3 }?.let { it[0] to "${it[1]}\t${it[2]}" } }
            .toMap()
        val patched = mutableListOf<String>()
        val updated = LinkedHashMap<String, String>()
        files.filter { it.isFile }.sortedBy { it.name }.forEach { file ->
            val signature = "${file.length()}\t${file.lastModified()}"
            if (known[file.name] != signature && runCatching { patchFile(file) }.getOrDefault(false)) {
                patched += file.name
            }
            updated[file.name] = "${file.length()}\t${file.lastModified()}"
        }
        if (updated != known || lines.firstOrNull() != STAMP_HEADER) {
            runCatching {
                stamp.parentFile?.mkdirs()
                stamp.writeText(STAMP_HEADER + "\n" + updated.entries.joinToString("") { (name, sig) -> "$name\t$sig\n" })
            }
        }
        return patched
    }

    private fun isElf(file: File): Boolean = runCatching {
        file.inputStream().use { input ->
            val magic = ByteArray(4)
            input.read(magic) == 4 && magic[0] == 0x7F.toByte() && magic[1] == 'E'.code.toByte() &&
                magic[2] == 'L'.code.toByte() && magic[3] == 'F'.code.toByte()
        }
    }.getOrDefault(false)
}
