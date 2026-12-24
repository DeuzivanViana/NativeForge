package io.nativeforge.core.toolchain

import io.nativeforge.core.common.process.ExecPolicy
import java.io.File
import java.util.concurrent.TimeUnit

/**
 * Finds out whether ccache runs on this device, by compiling a small file through it.
 *
 * ccache is only a speed-up, but every compile goes through it, so where it crashes nothing
 * builds. Seen on x86_64 emulators whose processor lacks AVX2: ccache uses it all the same to search
 * the source file and dies with SIGILL, while `ccache --version` works. [isBroken] then makes builds
 * call the compiler directly.
 *
 * The answer is kept in [stamp] for the installed ccache and the running system. A crash is tried
 * again once per app start; anything else that fails (a full disk, a slow device) decides nothing.
 */
internal class CompilerCacheCheck(
    private val ccache: File,
    private val stamp: File,
    private val temporaryDirectory: File,
    private val execPolicy: ExecPolicy,
    private val timeoutSeconds: Long = 30,
) {
    private var known: Pair<String, String>? = null
    private var checkedNow = false

    val isBroken: Boolean
        @Synchronized get() = verdict() == BROKEN

    /** Compiles with [compiler] unless the answer for this ccache is already known. */
    @Synchronized
    fun check(compiler: File, environment: Map<String, String>) {
        if (!ccache.isFile) return
        val verdict = verdict()
        if (verdict == WORKS || (verdict == BROKEN && checkedNow)) return
        temporaryDirectory.mkdirs()
        val source = File.createTempFile("ccache-check", ".c", temporaryDirectory)
        val output = File("${source.path}.o")
        try {
            source.writeText(SOURCE)
            val compile = listOf(compiler.path, "-c", source.path, "-o", output.path)
            // RECACHE: really compile and store, instead of answering from an earlier check.
            val exitCode = run(listOf(ccache.path) + compile, environment + ("CCACHE_RECACHE" to "1"))
            val result = when {
                exitCode == 0 && output.isFile -> WORKS
                // Killed by a signal. Only ccache's fault when the compiler alone does work.
                exitCode != null && exitCode > SIGNAL_EXIT && run(compile, environment) == 0 -> BROKEN
                else -> return
            }
            checkedNow = true
            remember(result)
        } finally {
            source.delete()
            output.delete()
        }
    }

    /** What is known about the installed ccache on the running system, or null. */
    private fun verdict(): String? {
        val signature = signature()
        val current = known?.takeIf { it.first == signature }
            ?: runCatching { stamp.readLines() }.getOrNull()
                ?.takeIf { it.size == 2 && it[0] == signature }
                ?.let { it[0] to it[1] }
        known = current
        if (current == null) checkedNow = false // another ccache, for example after an update
        return current?.second
    }

    private fun remember(verdict: String) {
        val signature = signature()
        known = signature to verdict
        runCatching {
            stamp.parentFile?.mkdirs()
            stamp.writeText("$signature\n$verdict\n")
        }
    }

    /** The kernel's version changes with system updates, after which a crash may be gone, or new. */
    private fun signature(): String = "${ccache.length()} ${ccache.lastModified()} ${System.getProperty("os.version")}"

    /** The exit code, or null when the program did not start or took too long. */
    private fun run(command: List<String>, environment: Map<String, String>): Int? = runCatching {
        val start = execPolicy.prepare(command, environment)
        // To a file: a full pipe would block the program. Redirect.DISCARD needs a newer Android.
        val process = ProcessBuilder(start.command)
            .directory(temporaryDirectory)
            .redirectErrorStream(true)
            .redirectOutput(File("/dev/null"))
            .apply { environment().putAll(start.environment) }
            .start()
        process.outputStream.close()
        try {
            if (process.waitFor(timeoutSeconds, TimeUnit.SECONDS)) process.exitValue() else null
        } finally {
            process.destroyForcibly()
        }
    }.getOrNull()

    private companion object {
        const val WORKS = "works"
        const val BROKEN = "broken"

        /** Processes killed by signal N end with this plus N. */
        const val SIGNAL_EXIT = 128

        /** Long enough for ccache's vectorized search, which small inputs skip. */
        val SOURCE = "/* ${"NativeForge checks that ccache works here. ".repeat(8)}*/\nint nativeforge_check(void) { return 0; }\n"
    }
}
