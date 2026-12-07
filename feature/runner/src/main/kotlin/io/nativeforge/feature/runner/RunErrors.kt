package io.nativeforge.feature.runner

import android.content.Context
import android.system.Os
import android.util.Log
import io.nativeforge.feature.runner.crash.NativeCrashHandler
import java.io.File

/**
 * Hands start-up errors from the runner process back to the IDE. The IDE sets
 * [ENV] to a file path in the launch environment; the runner (and the native
 * shim) write the reason there when a program cannot start, and a native crash
 * of the program writes its signal and backtrace there.
 */
object RunErrors {
    const val ENV = "NATIVEFORGE_ERROR_FILE"

    private const val TAG = "RunErrors"

    fun write(message: String) {
        val path = errorPath() ?: return
        runCatching { File(path).apply { parentFile?.mkdirs() }.writeText(message + "\n") }
    }

    /**
     * Call once the launch environment is set. Records a native crash of the program in the
     * error file, so the IDE can say why the window closed, and sends the program's stdout and
     * stderr to the log ("Program log"), where they would otherwise be lost.
     */
    fun watchProgram(context: Context) {
        if (!Posix.forwardStdioToLog(PROGRAM_LOG_TAG)) Log.w(TAG, "Could not forward stdout/stderr to the log")
        val path = errorPath() ?: return
        if (!NativeCrashHandler.install(File(path), context.getString(R.string.runner_program_crashed))) {
            Log.w(TAG, "Could not install the crash recorder")
        }
    }

    private fun errorPath(): String? = runCatching { Os.getenv(ENV) }.getOrNull()?.ifEmpty { null }

    /** Log tag of lines the program printed to stdout or stderr. */
    const val PROGRAM_LOG_TAG = "Program"
}
