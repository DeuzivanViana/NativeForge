package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.app.intel.CodeIntelService
import io.nativeforge.core.common.coroutines.withSlowNotice
import io.nativeforge.core.project.model.Project
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import java.io.File

/**
 * What the parts of the workspace ([WorkspaceFiles], [WorkspaceGit], [WorkspaceSearch],
 * [WorkspaceIntel], [WorkspaceConfig], [WorkspaceBuild]) share with [WorkspaceViewModel].
 *
 * The view model owns the screen state, the open documents and the editors, and implements
 * this once. Each part only sees this interface and the services it needs, so a part can be
 * read, changed and tested on its own (tests pass a fake host).
 *
 * Everything here is called on the main thread (the view model's scope); blocking work goes
 * to [io].
 */
internal interface WorkspaceHost {
    val scope: CoroutineScope

    /** Dispatcher for file and git I/O. */
    val io: CoroutineDispatcher

    /**
     * Dispatcher for heavy work the user isn't waiting on (the git status after a save or a
     * change in the tree), below the UI's priority on a phone. [io] unless the host has one.
     */
    val background: CoroutineDispatcher get() = io
    val strings: AppStrings
    val state: MutableStateFlow<WorkspaceUiState>

    /** Open documents by absolute path, including ones not shown in an editor right now. */
    val documents: MutableMap<String, EditorDocument>
    val editor: CodeEditorController
    val splitEditor: CodeEditorController

    /** The editor that has the focus: commands such as format or rename act on it. */
    val focusedEditor: CodeEditorController
    val intel: CodeIntelService

    fun showMessage(message: String)

    /** Opens [file] in an editor; by default in the one that has the focus. */
    fun openFile(file: File, inSplit: Boolean = state.value.splitOpen && state.value.splitFocused)

    /**
     * Opens [file] like [openFile] and returns once it is shown, with the editor showing it, or
     * null when it could not be opened. Use it to move the caret in a file that may not be open
     * yet: the file is read in the background, so a fixed delay is not enough on a slow device.
     */
    suspend fun showFile(file: File, inSplit: Boolean = state.value.splitOpen && state.value.splitFocused): CodeEditorController?

    /** Re-reads the explorer tree (and then the git status). */
    fun refreshFiles()

    fun refreshGit()

    /** Writes [path] when it has unsaved changes. */
    suspend fun save(path: String)

    /** Writes every open document with unsaved changes. */
    suspend fun saveAll()

    /** Re-reads the open files from disk after something else (git) changed them. */
    fun reloadOpenDocuments()

    /** A file or folder moved from [from] to [to]: open tabs follow it. */
    fun onMoved(from: String, to: String)

    /** A file or folder was deleted: its tabs close. */
    fun onDeleted(path: String)
}

internal val WorkspaceHost.project: Project? get() = state.value.project

/** True when the open project is in read-only mode (`readOnly` in nativeforge.json). */
internal val WorkspaceHost.readOnly: Boolean get() = state.value.readOnly

/**
 * In a read-only project, tells the user that the action would change it and returns true, so the
 * caller returns without doing it. False, with no message, in an editable project.
 */
internal fun WorkspaceHost.refuseIfReadOnly(): Boolean {
    if (!readOnly) return false
    showMessage(strings.get(R.string.read_only_refused))
    return true
}

/** Runs an editor command, with [label] in the status bar when it is not done at once. */
internal suspend fun <T> WorkspaceHost.whileBusy(label: String, block: suspend () -> T): T = withSlowNotice(
    show = { state.update { it.copy(busy = label) } },
    hide = { state.update { it.copy(busy = null) } },
    block = block,
)

/** The editor showing [path], or null when it is only open in the background (or not at all). */
internal fun WorkspaceHost.editorShowing(path: String): CodeEditorController? = when (path) {
    editor.document?.path -> editor
    splitEditor.document?.path -> splitEditor
    else -> null
}
