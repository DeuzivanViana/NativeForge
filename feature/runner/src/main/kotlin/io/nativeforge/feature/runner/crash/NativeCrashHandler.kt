package io.nativeforge.feature.runner.crash

import java.io.File

/**
 * Records native crashes (SIGSEGV, SIGABRT...) of the process that installs it: the signal
 * and a backtrace go to a file, then the signal goes on to Android's own handler, so the app
 * still ends and the system tombstone is still written. See `src/main/cpp/nf_crash_handler.c`.
 *
 * The IDE process installs it for its crash reports (`io.nativeforge.app.crash.CrashReporter`).
 * Program hosts in the `:runner` process install it with the run's error file instead
 * ([io.nativeforge.feature.runner.RunErrors]): a crash of the user's program is not a crash
 * of the IDE, but the IDE shows its signal and backtrace in the build output.
 */
object NativeCrashHandler {

    /**
     * Installs the handler once per process; false when the library could not be loaded.
     * [header], when not empty, is written as the record's first line.
     */
    fun install(reportFile: File, header: String = ""): Boolean = runCatching {
        System.loadLibrary("nativeforge_crash")
        reportFile.parentFile?.mkdirs()
        nativeInstall(reportFile.absolutePath, header)
    }.getOrDefault(false)

    @JvmStatic
    private external fun nativeInstall(path: String, header: String): Boolean
}
