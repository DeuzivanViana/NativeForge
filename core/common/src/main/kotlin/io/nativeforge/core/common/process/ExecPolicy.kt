package io.nativeforge.core.common.process

import java.io.File

/** A command as the system is asked to start it, with the environment it needs. */
data class ExecCommand(val command: List<String>, val environment: Map<String, String>)

/**
 * How installed tools and built programs are started. Every place that starts one asks the
 * policy, because Android may refuse to execute files in the app's data directory
 * (see [LinkerExec]). `command[0]` is a path.
 */
fun interface ExecPolicy {
    fun prepare(command: List<String>, environment: Map<String, String>): ExecCommand

    companion object {
        /** Starts files as they are. */
        val Direct = ExecPolicy { command, environment -> ExecCommand(command, environment) }
    }
}

/**
 * Starts programs in the app's data directory through the system's dynamic linker:
 * `/system/bin/linker64 <program> <arguments>`.
 *
 * Android 10 and newer refuse to execute such files to apps that target API 29 or newer, but let
 * them map code from there, which is all the linker does. The programs then start others
 * (make, ninja, clang and its linker), so [preload] (feature/exec's nf_exec.c) goes into every
 * process and does the same for them. The two follow the same rules; keep them in step.
 */
class LinkerExec(
    private val preload: File,
    /** Whether a file with this absolute, resolved path must go through the linker. */
    private val isAppFile: (String) -> Boolean = ::isAppDataPath,
    private val linkerDirectory: String = "/system/bin",
) : ExecPolicy {

    override fun prepare(command: List<String>, environment: Map<String, String>): ExecCommand {
        require(command.isNotEmpty()) { "command must not be empty" }
        val env = environment - SELF_EXE + (PRELOAD to joinPreloads(environment[PRELOAD]))
        var current = command
        repeat(MAX_SCRIPTS + 1) {
            val file = File(current.first())
            val real = runCatching { file.canonicalFile }.getOrDefault(file)
            // Anything else (a missing file, no permission) fails when it is started, with the system's own message.
            if (!isAppFile(real.path) || !real.isFile || !real.canExecute()) return ExecCommand(current, env)
            val header = readHeader(real)
            linkerFor(header)?.let { linker ->
                // argv[0] keeps the name it was started with (clang++ is a link to clang).
                return ExecCommand(listOf("$linkerDirectory/$linker", file.absolutePath) + current.drop(1), env + (SELF_EXE to real.path))
            }
            val interpreter = interpreterOf(header) ?: return ExecCommand(current, env)
            current = interpreter + current
        }
        return ExecCommand(current, env)
    }

    /** First, so that its wrappers win over any other preloaded library's. */
    private fun joinPreloads(existing: String?): String =
        (listOf(preload.path) + existing.orEmpty().split(':', ' ').filter { it.isNotEmpty() && it != preload.path }).joinToString(":")

    /** The linker that can run this ELF header, or null for a static program or another kind of file. */
    private fun linkerFor(header: ByteArray): String? {
        if (header.size < ELF_HEADER_SIZE || !ELF_MAGIC.indices.all { header[it] == ELF_MAGIC[it] }) return null
        val type = (header[ELF_TYPE_OFFSET].toInt() and 0xFF) or ((header[ELF_TYPE_OFFSET + 1].toInt() and 0xFF) shl 8)
        if (type != ELF_TYPE_DYN) return null
        return if (header[ELF_CLASS_OFFSET].toInt() == ELF_CLASS_64) "linker64" else "linker"
    }

    /** `#! interpreter [argument]`, split as the kernel does: at most one argument. Null when there is no such line. */
    private fun interpreterOf(header: ByteArray): List<String>? {
        if (header.size < 2 || header[0] != '#'.code.toByte() || header[1] != '!'.code.toByte()) return null
        val end = header.indexOf('\n'.code.toByte())
        if (end < 0 && header.size == HEADER_SIZE) return null // cut off: not the real path
        val line = header.copyOfRange(2, if (end < 0) header.size else end).decodeToString().trim(*BLANKS)
        if (line.isEmpty()) return null
        val split = line.indexOfAny(BLANKS)
        return if (split < 0) listOf(line) else listOf(line.substring(0, split), line.substring(split).trim(*BLANKS))
    }

    private fun readHeader(file: File): ByteArray = runCatching {
        file.inputStream().use { input ->
            val buffer = ByteArray(HEADER_SIZE)
            var size = 0
            while (size < buffer.size) {
                val read = input.read(buffer, size, buffer.size - size)
                if (read < 0) break
                size += read
            }
            buffer.copyOf(size)
        }
    }.getOrDefault(ByteArray(0))

    companion object {
        const val PRELOAD = "LD_PRELOAD"

        /** Tells [preload] which program the linker runs, for its answer to `/proc/self/exe`. */
        const val SELF_EXE = "NF_SELF_EXE"

        private const val MAX_SCRIPTS = 3
        private const val HEADER_SIZE = 1023
        private const val ELF_HEADER_SIZE = 52
        private const val ELF_CLASS_OFFSET = 4
        private const val ELF_CLASS_64 = 2
        private const val ELF_TYPE_OFFSET = 16
        private const val ELF_TYPE_DYN = 3
        private val ELF_MAGIC = byteArrayOf(0x7F, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte())
        private val BLANKS = charArrayOf(' ', '\t', '\r')

        /** App data on internal storage or on an SD card adopted as such; `/data/app` holds installed APKs, which may run. */
        fun isAppDataPath(path: String): Boolean =
            (path.startsWith("/data/") && !path.startsWith("/data/app/")) || path.startsWith("/mnt/expand/")
    }
}
