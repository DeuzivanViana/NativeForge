package io.nativeforge.feature.terminal

import android.content.Context
import com.termux.terminal.TerminalSession

/**
 * The interactive shells opened from the IDE's terminal button. They belong to the app's
 * process, not to a screen: leaving the terminal keeps them running, and opening it again shows
 * them. Android may still end the process while the app is in the background, which ends them.
 * Main thread only.
 */
internal object ShellSessions {

    /** The screen showing the sessions, told about output and changes. */
    interface Listener {
        fun onSessionOutput(session: TerminalSession)
        fun onSessionsChanged()
    }

    private val sessions = TerminalSessionList<TerminalSession>()
    private var appContext: Context? = null

    var listener: Listener? = null

    val all: List<TerminalSessionList.Entry<TerminalSession>> get() = sessions.all
    val selected: TerminalSessionList.Entry<TerminalSession>? get() = sessions.selected
    val isEmpty: Boolean get() = sessions.isEmpty
    val runningCount: Int get() = sessions.all.count { it.session.isRunning }

    fun find(session: TerminalSession) = sessions.find(session)

    /** Opens a new shell for [request] and selects it. */
    fun open(context: Context, request: ConsoleRequest): TerminalSessionList.Entry<TerminalSession> {
        appContext = context.applicationContext
        return sessions.add(TerminalSessionFactory.create(request, client)).also { changed() }
    }

    fun select(id: Long) {
        if (sessions.select(id)) changed()
    }

    fun rename(id: Long, name: String?) {
        if (sessions.rename(id, name)) changed()
    }

    /** Closes a session, killing its shell and whatever runs in it. */
    fun close(id: Long) {
        sessions.remove(id)?.session?.stop() ?: return
        changed()
    }

    fun closeAll() {
        sessions.clear().forEach { it.session.stop() }
        changed()
    }

    private fun changed() = listener?.onSessionsChanged()

    private val client = object : TerminalSessionClientBase() {
        override fun onTextChanged(changedSession: TerminalSession) {
            listener?.onSessionOutput(changedSession)
        }

        override fun onSessionFinished(finishedSession: TerminalSession) {
            // Also called for a session that was just closed: nothing left to show then.
            if (sessions.find(finishedSession) == null) return
            appContext?.let { finishedSession.appendNote(it.getString(R.string.terminal_session_exited, finishedSession.exitStatus)) }
            listener?.onSessionOutput(finishedSession)
            changed()
        }

        override fun onCopyTextToClipboard(session: TerminalSession, text: String?) {
            appContext?.let { TerminalClipboard.copy(it, text) }
        }

        override fun onPasteTextFromClipboard(session: TerminalSession?) {
            appContext?.let { TerminalClipboard.paste(it, session) }
        }
    }
}
