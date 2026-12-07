package io.nativeforge.feature.terminal

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import com.termux.terminal.TerminalSession
import com.termux.terminal.TerminalSessionClient
import java.io.File

/** Creates Termux sessions for a [ConsoleRequest]; shared by the console and the shell tabs. */
internal object TerminalSessionFactory {
    private const val TRANSCRIPT_ROWS = 4000
    private val SYSTEM_VARIABLES = setOf("BOOTCLASSPATH", "DEX2OATBOOTCLASSPATH", "SYSTEMSERVERCLASSPATH", "EXTERNAL_STORAGE", "ASEC_MOUNTPOINT")
    private val DEFAULT_ENVIRONMENT = mapOf("TERM" to "xterm-256color", "COLORTERM" to "truecolor", "LANG" to "en_US.UTF-8")

    /** The process starts once the session is attached to a laid out view (Termux's design). */
    fun create(request: ConsoleRequest, client: TerminalSessionClient): TerminalSession {
        val executable = request.executable ?: request.shell
        File(request.workingDirectory).mkdirs()
        // argv[0] is part of the argument array passed to the PTY helper.
        val argv = (listOf(File(executable).name) + request.arguments).toTypedArray()
        val environment = (systemEnvironment() + DEFAULT_ENVIRONMENT + request.environment).map { (k, v) -> "$k=$v" }.toTypedArray()
        return TerminalSession(executable, request.workingDirectory, argv, environment, TRANSCRIPT_ROWS, client)
    }

    /**
     * The session gets only the variables passed here, so keep the ones Android's own tools
     * need: `app_process` (used by `pkg` and Termux's `am`) fails without the class paths
     * and ANDROID_* roots, and TLS needs ANDROID_ROOT to find the system certificates.
     */
    private fun systemEnvironment(): Map<String, String> =
        System.getenv().filterKeys { it.startsWith("ANDROID_") || it in SYSTEM_VARIABLES }
}

/**
 * Kills the session's process. A session whose process never started has pid 0, and Termux's
 * `finishIfRunning` would then send SIGKILL to pid 0, which is this app's whole process group.
 */
internal fun TerminalSession.stop() {
    if (pid > 0) finishIfRunning()
}

/** Writes a dim note (such as "process exited") into the session's screen. */
internal fun TerminalSession.appendNote(text: String) {
    val bytes = "\r\n\u001b[2m[$text]\u001b[0m\r\n".toByteArray()
    emulator?.append(bytes, bytes.size)
}

internal object TerminalClipboard {
    fun copy(context: Context, text: String?) {
        val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        clipboard.setPrimaryClip(ClipData.newPlainText("terminal", text.orEmpty()))
    }

    fun paste(context: Context, session: TerminalSession?) {
        val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        val text = clipboard.primaryClip?.getItemAt(0)?.coerceToText(context)?.toString()
        if (!text.isNullOrEmpty()) session?.emulator?.paste(text)
    }
}
