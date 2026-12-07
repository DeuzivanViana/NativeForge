package io.nativeforge.feature.terminal

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.os.Bundle
import android.text.InputFilter
import android.text.InputType
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.PopupMenu
import android.widget.Toast
import com.termux.terminal.TerminalSession

/**
 * The IDE's terminal: several interactive shells, one tab each, that can be opened, switched,
 * renamed and closed. The sessions live in [ShellSessions], so they keep running when this
 * screen closes and are back when the terminal button opens it again. Programs run from the
 * IDE use [ConsoleActivity] instead, one per run.
 */
class TerminalSessionsActivity : Activity(), ShellSessions.Listener, SessionTabsBar.Listener {

    private lateinit var request: ConsoleRequest
    private lateinit var pane: TerminalPane
    private lateinit var tabs: SessionTabsBar

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        request = ConsoleContract.parse(intent)
        title = request.title
        pane = TerminalPane(
            this,
            request.fontSizeSp,
            currentSession = { ShellSessions.selected?.session },
            onEnterAfterExit = ::closeEnded,
        )
        tabs = SessionTabsBar(this, this)
        pane.setContent(tabs)
        ShellSessions.listener = this
        if (ShellSessions.isEmpty) ShellSessions.open(this, request) else showSelected()
    }

    /** The terminal button again while this screen is open: show the same sessions. */
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        request = ConsoleContract.parse(intent)
        request.fontSizeSp?.let(pane::setFontSize)
        if (ShellSessions.isEmpty) ShellSessions.open(this, request)
    }

    override fun onDestroy() {
        super.onDestroy()
        if (ShellSessions.listener === this) ShellSessions.listener = null
    }

    /** Leaving with shells still running: say they keep running, since the screen is gone. */
    override fun onPause() {
        super.onPause()
        val running = ShellSessions.runningCount
        if (isFinishing && running > 0) {
            val message = resources.getQuantityString(R.plurals.terminal_sessions_keep_running, running, running)
            Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
        }
    }

    // ShellSessions.Listener

    override fun onSessionOutput(session: TerminalSession) {
        if (session === ShellSessions.selected?.session) pane.onScreenUpdated()
    }

    override fun onSessionsChanged() = showSelected()

    // SessionTabsBar.Listener

    override fun onSelectSession(id: Long) = ShellSessions.select(id)

    override fun onCloseSession(id: Long) = ShellSessions.close(id)

    override fun onNewSession() {
        ShellSessions.open(this, request)
        pane.showKeyboard()
    }

    override fun onSessionActions(id: Long, anchor: View) {
        PopupMenu(this, anchor).apply {
            menu.add(R.string.terminal_rename_session).setOnMenuItemClickListener { rename(id); true }
            menu.add(R.string.terminal_close_session).setOnMenuItemClickListener { ShellSessions.close(id); true }
        }.show()
    }

    override fun onSessionMenu(anchor: View) {
        val selected = ShellSessions.selected
        PopupMenu(this, anchor).apply {
            menu.add(R.string.terminal_new_session).setOnMenuItemClickListener { onNewSession(); true }
            menu.add(R.string.terminal_sessions).setOnMenuItemClickListener { showSessionList(); true }
            if (selected != null) {
                menu.add(R.string.terminal_rename_session).setOnMenuItemClickListener { rename(selected.id); true }
                menu.add(R.string.terminal_close_session).setOnMenuItemClickListener { ShellSessions.close(selected.id); true }
            }
            if (ShellSessions.all.size > 1) {
                menu.add(R.string.terminal_close_all_sessions).setOnMenuItemClickListener { confirmCloseAll(); true }
            }
        }.show()
    }

    private fun showSelected() {
        val selected = ShellSessions.selected
        if (selected == null) {
            // The last session was closed: nothing left to show.
            finish()
            return
        }
        tabs.render(ShellSessions.all.map { SessionTabsBar.Tab(it.id, nameOf(it), it.session.isRunning) }, selected.id)
        pane.attach(selected.session)
        title = nameOf(selected)
    }

    private fun nameOf(entry: TerminalSessionList.Entry<TerminalSession>): String =
        entry.displayName { getString(R.string.terminal_session_default_name, it) }

    /** Enter in a session whose shell has ended closes that session. */
    private fun closeEnded(session: TerminalSession): Boolean {
        val entry = ShellSessions.find(session) ?: return false
        ShellSessions.close(entry.id)
        return true
    }

    /** All sessions with their state and folder; tap one to switch to it. */
    private fun showSessionList() {
        val entries = ShellSessions.all
        val labels = entries.map { entry ->
            val session = entry.session
            val state = if (session.isRunning) getString(R.string.terminal_session_running)
            else getString(R.string.terminal_session_ended, session.exitStatus)
            val folder = session.cwd?.let(::shortPath)
            listOfNotNull(nameOf(entry), state, folder).joinToString(" · ")
        }.toTypedArray()
        val checked = entries.indexOfFirst { it.id == ShellSessions.selected?.id }
        AlertDialog.Builder(this)
            .setTitle(R.string.terminal_sessions)
            .setSingleChoiceItems(labels, checked) { dialog, which ->
                ShellSessions.select(entries[which].id)
                dialog.dismiss()
            }
            .setPositiveButton(R.string.terminal_new_session) { _, _ -> onNewSession() }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun shortPath(path: String): String {
        val home = request.workingDirectory.trimEnd('/')
        return when {
            path == home -> "~"
            path.startsWith("$home/") -> "~" + path.removePrefix(home)
            else -> path
        }
    }

    private fun rename(id: Long) {
        val entry = ShellSessions.all.firstOrNull { it.id == id } ?: return
        val input = EditText(this).apply {
            setText(entry.customName.orEmpty())
            hint = nameOf(entry.copy(customName = null))
            setSingleLine()
            inputType = InputType.TYPE_CLASS_TEXT
            imeOptions = EditorInfo.IME_ACTION_DONE
            filters = arrayOf(InputFilter.LengthFilter(TerminalSessionList.MAX_NAME_LENGTH))
            setSelection(text.length)
        }
        val frame = FrameLayout(this).apply {
            setPadding(input.dp(20), input.dp(8), input.dp(20), 0)
            addView(input)
        }
        val dialog = AlertDialog.Builder(this)
            .setTitle(R.string.terminal_rename_session)
            .setMessage(R.string.terminal_rename_hint)
            .setView(frame)
            .setPositiveButton(android.R.string.ok) { _, _ -> ShellSessions.rename(id, input.text.toString()) }
            .setNegativeButton(android.R.string.cancel, null)
            .create()
        input.setOnEditorActionListener { _, action, _ ->
            if (action != EditorInfo.IME_ACTION_DONE) return@setOnEditorActionListener false
            ShellSessions.rename(id, input.text.toString())
            dialog.dismiss()
            true
        }
        dialog.show()
    }

    private fun confirmCloseAll() {
        val count = ShellSessions.all.size
        AlertDialog.Builder(this)
            .setTitle(R.string.terminal_close_all_sessions)
            .setMessage(resources.getQuantityString(R.plurals.terminal_close_all_message, count, count))
            .setPositiveButton(R.string.terminal_close_all) { _, _ -> ShellSessions.closeAll() }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }
}
