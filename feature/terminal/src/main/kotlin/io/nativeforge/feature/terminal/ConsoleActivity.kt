package io.nativeforge.feature.terminal

import android.app.Activity
import android.os.Bundle
import com.termux.terminal.TerminalSession
import io.nativeforge.feature.metrics.ConsoleMetricsBar

/**
 * Full-screen terminal backed by Termux's terminal emulator, for one compiled console program
 * (run from the IDE or from an exported app), with a real PTY so that programs reading stdin
 * (scanf, std::cin, ncurses) behave as on a desktop. The program ends with the screen.
 * The IDE's interactive shells use [TerminalSessionsActivity] instead.
 */
class ConsoleActivity : Activity() {

    private lateinit var pane: TerminalPane
    private lateinit var session: TerminalSession
    private var performance: ConsoleMetricsBar? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val request = ConsoleContract.parse(intent)
        title = request.title

        pane = TerminalPane(
            this,
            request.fontSizeSp,
            currentSession = { if (::session.isInitialized) session else null },
            onEnterAfterExit = { finish(); true },
        )
        session = TerminalSessionFactory.create(request, SessionClient())
        pane.attach(session)

        // Only for programs run from the IDE with the project's performance overlay on.
        performance = if (request.performanceOverlay && request.executable != null) ConsoleMetricsBar(this) { session.pid } else null
        pane.setContent(*listOfNotNull(performance?.view).toTypedArray())
    }

    override fun onStart() {
        super.onStart()
        performance?.onStart()
    }

    override fun onStop() {
        performance?.onStop()
        super.onStop()
    }

    override fun onDestroy() {
        super.onDestroy()
        if (::session.isInitialized) session.stop()
    }

    private inner class SessionClient : TerminalSessionClientBase() {
        override fun onTextChanged(changedSession: TerminalSession) = pane.onScreenUpdated()

        override fun onTitleChanged(changedSession: TerminalSession) {
            changedSession.title?.let { title = it }
        }

        override fun onSessionFinished(finishedSession: TerminalSession) {
            finishedSession.appendNote(getString(R.string.terminal_process_exited, finishedSession.exitStatus))
            pane.onScreenUpdated()
        }

        override fun onCopyTextToClipboard(session: TerminalSession, text: String?) =
            TerminalClipboard.copy(this@ConsoleActivity, text)

        override fun onPasteTextFromClipboard(session: TerminalSession?) =
            TerminalClipboard.paste(this@ConsoleActivity, session)
    }
}
