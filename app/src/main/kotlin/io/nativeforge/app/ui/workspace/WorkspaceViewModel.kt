package io.nativeforge.app.ui.workspace

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.nativeforge.app.R
import io.nativeforge.app.ui.progress.TaskStatus
import io.nativeforge.app.di.AppContainer
import io.nativeforge.app.intel.CodeIntelService
import io.nativeforge.app.intel.IntelStatus
import io.nativeforge.core.assets.AssetKinds
import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.system.CMakeProgram
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.lsp.SignatureHelp
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.search.SearchMatch
import io.nativeforge.core.project.search.SearchQuery
import io.nativeforge.core.project.tree.DiskChanges
import io.nativeforge.core.project.tree.ProjectFiles
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import io.nativeforge.feature.editor.highlight.HighlightMode
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineExceptionHandler
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.File

/**
 * The workspace screen: open files, tabs, the split editor and saving. The rest is delegated to
 * one part per feature, each in its own file and sharing state through [WorkspaceHost]:
 * [WorkspaceFiles] (explorer), [WorkspaceGit] (Changes), [WorkspaceSearch] (search in project),
 * [WorkspaceIntel] (clangd and clang-format), [WorkspaceConfig] (nativeforge.json) and
 * [WorkspaceBuild] (build, run, output, libraries). The public functions below are the screen's
 * API and stay here so the screen depends on one class.
 */
class WorkspaceViewModel(
    private val container: AppContainer,
    private val projectName: String,
    private val io: CoroutineDispatcher = container.dispatchers.io,
) : ViewModel() {

    /**
     * The scope every workspace coroutine runs in: the view model's, plus a handler that turns
     * an unexpected exception (a full disk, a removed SD card, a folder deleted from a terminal)
     * into a message. Without it, one failed write in a coroutine ends the whole app and every
     * other unsaved file with it.
     */
    private val safeScope = CoroutineScope(
        viewModelScope.coroutineContext + CoroutineExceptionHandler { _, error ->
            container.logger.error(TAG, "Workspace task failed", error)
            showMessage(container.strings.get(R.string.workspace_unexpected_error, error.message ?: error.javaClass.simpleName))
        },
    )

    val editor = CodeEditorController()

    /** Right-hand editor of the split view. */
    val splitEditor = CodeEditorController()
    private val documents = LinkedHashMap<String, EditorDocument>()

    /** Open files changed by something else (terminal, a program, the remote IDE); see [reloadChangedOnDisk]. */
    private val diskChanges = DiskChanges()
    val intel = CodeIntelService(viewModelScope, container.dispatchers)

    /** The editor that has the focus: commands such as format or rename act on it. */
    val focusedEditor: CodeEditorController
        get() = if (_state.value.splitOpen && _state.value.splitFocused) splitEditor else editor
    private val _state = MutableStateFlow(WorkspaceUiState())
    val state: StateFlow<WorkspaceUiState> = _state.asStateFlow()

    // Declared before `init`, like everything `init` can reach: the project can open before the
    // constructor returns, and later properties are still null then.

    private val host: WorkspaceHost = object : WorkspaceHost {
        override val scope get() = safeScope
        override val io get() = this@WorkspaceViewModel.io
        override val background get() = container.dispatchers.background
        override val strings get() = container.strings
        override val state get() = _state
        override val documents get() = this@WorkspaceViewModel.documents
        override val editor get() = this@WorkspaceViewModel.editor
        override val splitEditor get() = this@WorkspaceViewModel.splitEditor
        override val focusedEditor get() = this@WorkspaceViewModel.focusedEditor
        override val intel get() = this@WorkspaceViewModel.intel
        override fun showMessage(message: String) = this@WorkspaceViewModel.showMessage(message)
        override fun openFile(file: File, inSplit: Boolean) = this@WorkspaceViewModel.openFile(file, inSplit)
        override suspend fun showFile(file: File, inSplit: Boolean) = this@WorkspaceViewModel.showFile(file, inSplit)
        override fun refreshFiles() = explorer.refresh()
        override fun refreshGit() = git.refresh()
        override suspend fun save(path: String) { this@WorkspaceViewModel.save(path) }
        override suspend fun saveAll() = saveOpenDocuments()
        override fun reloadOpenDocuments() = this@WorkspaceViewModel.reloadOpenDocuments()
        override fun onMoved(from: String, to: String) = remapPaths(from, to)
        override fun onDeleted(path: String) = closeDeleted(path)
    }
    private val explorer: WorkspaceFiles = WorkspaceFiles(host)
    private val git: WorkspaceGit = WorkspaceGit(
        host,
        git = { container.git },
        identity = { container.settings.settings.value.let { WorkspaceGit.identityOf(it.gitName, it.gitEmail) } },
        credentials = container.gitCredentials,
    )
    private val projectSearch = WorkspaceSearch(host)
    private val codeIntel = WorkspaceIntel(host, container.settings.settings, container.toolchain, container.buildProject, container.packageManager)
    private val indentation = WorkspaceIndentation(host, container.settings.settings)
    private val config = WorkspaceConfig(host, container.projectRepository, codeIntel)
    private val builds = WorkspaceBuild(host, config, codeIntel, container.buildProject, container.packageManager)

    /** Pending auto saves by path. */
    private val autoSaves = HashMap<String, Job>()

    /** Serializes file writes (see [save]). */
    private val saveLock = Mutex()

    /**
     * Build output, apart from [state] so that a fast build only recomposes the output panel,
     * not the whole workspace. Lines are batched (see [BuildLog]).
     */
    val log: StateFlow<List<LogLine>> get() = builds.log

    /** The step of the running build, install or clean, apart from [state] like [log]. */
    val buildProgress: StateFlow<TaskStatus?> get() = builds.progress
    val search: StateFlow<ProjectSearchState> get() = projectSearch.state
    val catalog get() = builds.catalog

    init {
        val onChanged: (EditorDocument) -> Unit = { document ->
            _state.update { it.copy(dirtyFiles = it.dirtyFiles + document.path) }
            intel.textChanged(document.path) { document.text() }
            scheduleAutoSave(document.path)
        }
        editor.onContentChanged = onChanged
        splitEditor.onContentChanged = onChanged
        editor.onSignatureHelpTrigger = { opened -> codeIntel.signatureHelpTrigger(editor, opened) }
        splitEditor.onSignatureHelpTrigger = { opened -> codeIntel.signatureHelpTrigger(splitEditor, opened) }
        editor.onFocused = { _state.update { it.copy(splitFocused = false) }; codeIntel.refreshLiveCounts() }
        splitEditor.onFocused = { _state.update { it.copy(splitFocused = true) }; codeIntel.refreshLiveCounts() }
        safeScope.launch {
            intel.diagnostics.collect { all ->
                editor.document?.path?.let { path -> editor.setDiagnostics(path, all[path].orEmpty()) }
                splitEditor.document?.path?.let { path -> splitEditor.setDiagnostics(path, all[path].orEmpty()) }
                codeIntel.refreshLiveCounts()
            }
        }
        safeScope.launch {
            // Read-only mode (nativeforge.json) locks both editors; it can change while open.
            _state.map { it.readOnly }.distinctUntilChanged().collect { readOnly ->
                editor.readOnly = readOnly
                splitEditor.readOnly = readOnly
            }
        }
        safeScope.launch {
            intel.status.collect { status ->
                val ready = status == IntelStatus.Ready
                editor.intelligence = if (ready) intel else null
                splitEditor.intelligence = if (ready) intel else null
                _state.update { it.copy(intelStatus = status) }
            }
        }
        safeScope.launch {
            when (val result = container.projectRepository.open(projectName)) {
                is Outcome.Success -> {
                    _state.update { it.copy(project = result.value) }
                    explorer.refresh()
                    // The first file is found and read off the main thread (a project in shared
                    // storage can take a while to list) and shown before clangd starts, so the
                    // editor appears first and clangd's start-up parse doesn't compete with it.
                    val first = withContext(io) { ProjectFiles.defaultSourceFile(result.value.sourceDirectory) }
                    first?.let { file ->
                        // A file that can't be read must not keep clangd and the watcher from starting.
                        try {
                            showFile(file, inSplit = false)
                        } catch (e: kotlinx.coroutines.CancellationException) {
                            throw e
                        } catch (e: Exception) {
                            container.logger.warn(TAG, "Could not open ${file.path}", e)
                        }
                    }
                    codeIntel.start()
                    codeIntel.watchInstalledPackages()
                    explorer.watch()
                }
                is Outcome.Failure -> showMessage(result.error.message)
            }
        }
    }

    // ---- Explorer (WorkspaceFiles) ----

    fun refreshFiles() = explorer.refresh()

    fun toggleDirectory(relativePath: String) = explorer.toggleDirectory(relativePath)

    /** Every file of the project, for "Go to file" (the explorer only lists open folders). */
    suspend fun allFiles(): List<FileNode> = explorer.allFiles()

    fun collapseAll() = explorer.collapseAll()

    fun createFile(relativePath: String) = explorer.createFile(relativePath)

    fun createFolder(relativePath: String) = explorer.createFolder(relativePath)

    /** Renames a file or folder in place; open editors follow the new path. */
    fun rename(file: File, newName: String) = explorer.rename(file, newName)

    /** Deletes a file or folder (with its contents) and closes its editors. */
    fun delete(file: File) = explorer.delete(file)

    // ---- Opening files ----

    fun openFile(file: File, inSplit: Boolean = _state.value.splitOpen && _state.value.splitFocused) {
        if (file.isDirectory) return
        if (AssetKinds.of(file) != null && !inSplit) {
            _state.update { it.copy(assetFile = file) }
            return
        }
        safeScope.launch { showFile(file, inSplit) }
    }

    /** [openFile] that returns once the file is shown, with the editor showing it (null when it could not be opened). */
    private suspend fun showFile(file: File, inSplit: Boolean): CodeEditorController? {
        if (file.isDirectory) return null
        if (AssetKinds.of(file) != null && !inSplit) {
            _state.update { it.copy(assetFile = file) }
            return null
        }
        if (inSplit) return showInSplit(file)
        if (file.path == _state.value.splitFile) {
            // One document cannot be shown by both editors (they would share the caret).
            splitEditor.focus()
            return splitEditor
        }
        val document = documents[file.path] ?: withContext(io) { readDocument(file, explain = true) }
            ?.also { documents[file.path] = it } ?: return null
        editor.open(document)
        when (document.highlightMode) {
            HighlightMode.FULL -> Unit
            HighlightMode.VIEWPORT -> showMessage(container.strings.get(R.string.editor_file_large, file.name))
            HighlightMode.OFF -> showMessage(container.strings.get(R.string.editor_file_very_large, file.name))
        }
        intel.opened(document.path) { document.text() }
        editor.setDiagnostics(document.path, intel.diagnostics.value[document.path].orEmpty())
        _state.update {
            it.copy(
                openFiles = if (file.path in it.openFiles) it.openFiles else it.openFiles + file.path,
                activeFile = file.path,
            )
        }
        codeIntel.refreshLiveCounts()
        return editor
    }

    /**
     * Reads [file] as an editor document, or null when it cannot be edited (missing, a link out
     * of the project, too large, binary). With [explain], the reason is shown. Runs on [io].
     */
    private fun readDocument(file: File, explain: Boolean): EditorDocument? {
        val root = _state.value.project?.root
        val reason = when {
            !file.isFile -> return null
            root != null && ProjectFiles.escapesThroughLink(root, file) -> R.string.editor_file_is_link
            file.length() > ProjectFiles.MAX_EDITABLE_BYTES -> R.string.editor_file_too_large
            ProjectFiles.looksBinary(file) -> R.string.editor_file_binary
            else -> {
                // Stamped before reading: a write in between only causes one extra reload.
                diskChanges.remember(file.path)
                return EditorDocument(file.path, file.readText())
            }
        }
        if (explain) showMessage(container.strings.get(reason, file.name))
        return null
    }

    private suspend fun loadDocument(file: File): EditorDocument? =
        documents[file.path] ?: withContext(io) { readDocument(file, explain = false) }?.also { documents[file.path] = it }

    fun closeAssetViewer() = _state.update { it.copy(assetFile = null) }

    // ---- Split editor ----

    /** Shows or hides the right-hand editor; it starts with the next open tab. */
    fun toggleSplit() {
        val state = _state.value
        if (state.splitOpen) {
            state.splitFile?.let { path -> safeScope.launch { save(path) } }
            splitEditor.close()
            _state.update { it.copy(splitOpen = false, splitFile = null, splitFocused = false) }
            editor.focus()
            return
        }
        val candidate = state.openFiles.firstOrNull { it != state.activeFile }
        _state.update { it.copy(splitOpen = true, splitFocused = true) }
        if (candidate != null) openInSplit(File(candidate)) else splitEditor.close()
    }

    fun focusOtherEditor() {
        if (!_state.value.splitOpen) return
        if (_state.value.splitFocused) editor.focus() else splitEditor.focus()
        _state.update { it.copy(splitFocused = !it.splitFocused) }
    }

    private fun openInSplit(file: File) {
        safeScope.launch { showInSplit(file) }
    }

    private suspend fun showInSplit(file: File): CodeEditorController? {
        if (file.path == _state.value.activeFile) {
            // Move the file to the split pane and show another tab on the left.
            val other = _state.value.openFiles.firstOrNull { it != file.path && it != _state.value.splitFile }
            if (other == null) {
                showMessage(container.strings.get(R.string.editor_split_needs_other_file))
                return null
            }
            showFile(File(other), inSplit = false)
        }
        val document = loadDocument(file) ?: run {
            showMessage(container.strings.get(R.string.editor_cannot_open, file.name))
            return null
        }
        _state.value.splitFile?.takeIf { it != file.path }?.let { save(it) }
        splitEditor.open(document)
        intel.opened(document.path) { document.text() }
        splitEditor.setDiagnostics(document.path, intel.diagnostics.value[document.path].orEmpty())
        _state.update {
            it.copy(
                splitOpen = true,
                splitFile = file.path,
                openFiles = if (file.path in it.openFiles) it.openFiles else it.openFiles + file.path,
            )
        }
        return splitEditor
    }

    // ---- Tabs ----

    fun selectTab(offset: Int) {
        val files = _state.value.openFiles
        if (files.size < 2) return
        val current = files.indexOf(_state.value.activeFile).coerceAtLeast(0)
        var index = Math.floorMod(current + offset, files.size)
        if (files[index] == _state.value.splitFile) index = Math.floorMod(index + offset.coerceIn(-1, 1), files.size)
        openFile(File(files[index]), inSplit = false)
    }

    fun closeActiveTab() {
        val state = _state.value
        if (state.splitOpen && state.splitFocused) return toggleSplit()
        state.activeFile?.let(::closeFile)
    }

    fun closeFile(path: String) {
        safeScope.launch {
            // Closing must not throw unsaved edits away: the tab stays open when the write failed.
            if (!save(path)) return@launch
            documents.remove(path)
            diskChanges.forget(path)
            intel.closed(path)
            if (path == _state.value.splitFile) {
                splitEditor.close()
                _state.update { it.copy(splitFile = null) }
            }
            val remaining = _state.value.openFiles - path
            _state.update {
                it.copy(
                    openFiles = remaining,
                    activeFile = if (it.activeFile == path) remaining.lastOrNull { other -> other != it.splitFile } else it.activeFile,
                )
            }
            if (_state.value.activeFile == null) editor.close()
            _state.value.activeFile?.let { openFile(File(it)) }
        }
    }

    /**
     * Open tabs follow a file or folder renamed from [from] to [to]. Both editors get the
     * document under its new path: an editor left on the old one would keep taking edits that
     * no save ever writes.
     */
    private fun remapPaths(from: String, to: String) {
        fun map(path: String) = ProjectFiles.remap(path, from, to)
        val remapped = LinkedHashMap<String, EditorDocument>()
        documents.forEach { (path, doc) ->
            val moved = map(path)
            if (moved != path) intel.closed(path)
            remapped[moved] = if (moved != path) doc.copyTo(moved) else doc
        }
        documents.clear()
        documents.putAll(remapped)
        diskChanges.moved(from, to)
        _state.update { state ->
            state.copy(
                openFiles = state.openFiles.map(::map),
                activeFile = state.activeFile?.let(::map),
                splitFile = state.splitFile?.let(::map),
                dirtyFiles = state.dirtyFiles.map(::map).toSet(),
            )
        }
        reshowEditors()
    }

    /**
     * Closes the tabs of a deleted file, or of the files of a deleted folder. Only what is
     * really gone closes: when the delete failed half way, the files still there keep their tab
     * and their unsaved edits.
     */
    private fun closeDeleted(path: String) {
        val gone = _state.value.openFiles.filter { ProjectFiles.isAtOrUnder(it, path) && !File(it).exists() }
        gone.forEach { open ->
            documents.remove(open)
            diskChanges.forget(open)
            intel.closed(open)
        }
        _state.update { it.copy(openFiles = it.openFiles - gone.toSet(), dirtyFiles = it.dirtyFiles - gone.toSet()) }
        reshowEditors()
    }

    /**
     * Re-reads open files from disk after git changed them. Unsaved edits were saved first; a
     * file whose save failed keeps its edits rather than lose them to the version on disk.
     */
    private fun reloadOpenDocuments() {
        val dirty = _state.value.dirtyFiles
        documents.keys.retainAll(dirty)
        reshowEditors()
    }

    /**
     * Shows the active file and the split file again after their paths or documents changed;
     * tabs of files that no longer exist close, and an editor with nothing left to show empties.
     */
    private fun reshowEditors() {
        val state = _state.value
        val existing = state.openFiles.filter { it in documents || File(it).isFile }
        val split = state.splitFile?.takeIf { it in existing }
        val active = state.activeFile?.takeIf { it in existing && it != split } ?: existing.lastOrNull { it != split }
        _state.update { it.copy(openFiles = existing, activeFile = active, splitFile = split) }
        // An editor that still shows the current document of its file is left alone (caret, scroll).
        when {
            split == null -> if (state.splitFile != null) splitEditor.close()
            documents[split] == null || splitEditor.document !== documents[split] -> openInSplit(File(split))
        }
        when {
            active == null -> editor.close()
            documents[active] == null || editor.document !== documents[active] -> openFile(File(active), inSplit = false)
        }
    }

    // ---- Saving ----

    fun saveAll() {
        safeScope.launch { saveOpenDocuments() }
    }

    private suspend fun saveOpenDocuments() = documents.keys.toList().forEach { save(it) }

    /**
     * Writes [path] when it has unsaved changes. Returns false when writing failed (the file
     * stays unsaved and a message says why), so callers can keep the tab open.
     */
    private suspend fun save(path: String, format: Boolean = true): Boolean {
        val document = documents[path] ?: return true
        if (path !in _state.value.dirtyFiles) return true
        if (_state.value.readOnly) {
            // Only edits made before the mode was turned on from outside (a terminal, git) get
            // here: they stay in the tab rather than be written or thrown away.
            showMessage(container.strings.get(R.string.read_only_unsaved, File(path).name))
            return false
        }
        if (format && container.settings.settings.value.formatOnSave) {
            host.editorShowing(path)?.let { controller -> codeIntel.formatInPlace(controller, document, quiet = true) }
        }
        val text = document.text()
        val written = withContext(io) {
            // One save of a file at a time: an auto save and an explicit save must not race.
            saveLock.withLock {
                runCatching {
                    SafeFiles.writeTextAtomically(File(path), text)
                    diskChanges.remember(path)
                }
            }
        }
        written.exceptionOrNull()?.let { error ->
            if (error is kotlinx.coroutines.CancellationException) throw error
            container.logger.warn(TAG, "Could not save $path", error)
            showMessage(container.strings.get(R.string.editor_save_failed, File(path).name, error.message ?: error.javaClass.simpleName))
            return false
        }
        intel.saved(path)
        // Typed again while the file was being written: it stays unsaved.
        if (document.text() == text) _state.update { it.copy(dirtyFiles = it.dirtyFiles - path) }
        // Edited in the editor: the dialogs and code intelligence follow it at once. A half-typed
        // (invalid) file is ignored here; a build reports it.
        if (config.isConfigFile(path)) config.reload()
        // Auto saves happen at every pause in typing; the Changes list follows explicit saves.
        if (format && _state.value.git != null) git.refresh()
        return true
    }

    /**
     * With auto save on, a file is written [AUTO_SAVE_DELAY_MS] after the last key, without
     * formatting it: no work while typing, and little to lose if the app is killed.
     */
    private fun scheduleAutoSave(path: String) {
        if (!container.settings.settings.value.autoSave || _state.value.readOnly) return
        autoSaves.remove(path)?.cancel()
        autoSaves[path] = safeScope.launch {
            delay(AUTO_SAVE_DELAY_MS)
            autoSaves.remove(path)
            save(path, format = false)
        }
    }

    // ---- Code intelligence (WorkspaceIntel) ----

    /** Settings changed (code intelligence or clang-tidy toggled): restart clangd if needed. */
    fun applyIntelSettings(enabled: Boolean, clangTidy: Boolean) = codeIntel.applySettings(enabled, clangTidy)

    /** F12: opens the definition of the symbol under the caret. */
    fun goToDefinition() = codeIntel.goToDefinition()

    /** Ctrl+Shift+I: shows the type and documentation of the symbol under the caret. */
    fun showHover() = codeIntel.showHover()

    fun dismissHover() = codeIntel.dismissHover()

    /** Shift+F12: lists the places the symbol under the caret is used. */
    fun findReferences() = codeIntel.findReferences()

    fun dismissReferences() = codeIntel.dismissReferences()

    /** Ctrl+Shift+Space: parameter hints for the call around the caret. */
    fun showParameterHints() = codeIntel.showParameterHints()

    fun dismissParameterHints() = codeIntel.dismissParameterHints()

    /** Parameter hints showing for the call around the caret, or null. */
    val signatureHelp: StateFlow<SignatureHelp?> get() = codeIntel.signatureHelp

    /** F2: renames the symbol under the caret in every project file that uses it. */
    fun rename(newName: String) = codeIntel.renameSymbol(newName)

    /** Shift+Alt+F: formats the focused file with clang-format. */
    fun formatDocument(quiet: Boolean = false) = codeIntel.formatDocument(quiet)

    fun convertIndentation() = indentation.convertFile()

    /** Gives every source file of the project its tab width. */
    fun convertProjectIndentation() = indentation.convertProject()

    /**
     * Sets the open project's tab width (null follows Settings). With [convert], the code that
     * is already there changes to it too.
     */
    fun setTabWidth(width: Int?, convert: Boolean) = config.setTabWidth(width) { if (convert) indentation.convertProject() }

    /**
     * "Reanalyze project": re-reads nativeforge.json, then restarts clangd with the installed
     * libraries so every open file and the project headers it includes are parsed again.
     */
    fun reanalyzeProject() {
        safeScope.launch {
            config.reload(refreshIntel = false)
            codeIntel.reanalyze()
        }
    }

    /** The app left the screen (home button, a running program): clangd stops if it stays away. */
    fun onAppHidden() = intel.appHidden()

    /**
     * Back on screen: clangd starts again if it was stopped while away, and open files that the
     * terminal or a program changed meanwhile are read again.
     */
    fun onAppShown() {
        intel.appShown()
        reloadChangedOnDisk()
    }

    /**
     * Re-reads open files that changed on disk since the editor read or saved them. A file with
     * unsaved edits keeps them (a message says the disk has another version, which the next save
     * replaces); the others show the new text, so a save no longer puts the old text back.
     */
    private fun reloadChangedOnDisk() {
        safeScope.launch {
            val changes = withContext(io) { diskChanges.check(_state.value.dirtyFiles) }
            if (changes.conflicts.isNotEmpty()) {
                showMessage(container.strings.get(R.string.editor_changed_on_disk_unsaved, names(changes.conflicts)))
            }
            val reload = changes.reload.filter { it in documents && it !in _state.value.dirtyFiles }
            if (reload.isEmpty()) return@launch
            reload.forEach { documents.remove(it) }
            reshowEditors()
            showMessage(container.strings.get(R.string.editor_reloaded_from_disk, names(reload)))
        }
    }

    private fun names(paths: List<String>): String = paths.joinToString(", ") { File(it).name }

    // ---- Git (WorkspaceGit) ----

    /** Reads the repository status in the background; cheap enough to run after each save. */
    fun refreshGit() = git.refresh()

    fun initGit() = git.init()

    fun stage(paths: List<String>) = git.stage(paths)

    fun unstage(paths: List<String>) = git.unstage(paths)

    fun commit(message: String, amend: Boolean = false) = git.commit(message, amend)

    fun undoLastCommit() = git.undoLastCommit()

    fun commitDraftShown() = git.commitDraftShown()

    fun abortMerge() = git.abortMerge()

    fun addToGitignore(relativePath: String, isDirectory: Boolean) = git.ignore(relativePath, isDirectory)

    fun pull() = git.pull()

    fun push(pushTags: Boolean = false) = git.push(pushTags)

    fun fetch(remote: String? = null) = git.fetch(remote)

    fun requestGitSignIn() = git.requestSignIn()

    fun gitSignIn(username: String, token: String, remember: Boolean) = git.signIn(username, token, remember)

    fun forgetGitSignIn() = git.forgetSignIn()

    fun cancelGitSignIn() = git.cancelSignIn()

    fun showDiff(relativePath: String) = git.showDiff(relativePath)

    fun closeDiff() = git.closeDiff()

    fun discard(relativePath: String) = git.discard(relativePath)

    fun openBranches() = git.openBranches()

    fun checkoutBranch(name: String) = git.checkout(name)

    fun createBranch(name: String, startPoint: String?, checkout: Boolean) = git.createBranch(name, startPoint, checkout)

    fun renameBranch(from: String, to: String) = git.renameBranch(from, to)

    fun deleteBranch(name: String, force: Boolean) = git.deleteBranch(name, force)

    fun mergeBranch(name: String) = git.merge(name)

    fun openHistory() = git.openHistory()

    fun loadMoreHistory() = git.loadMoreHistory()

    fun showCommit(id: String) = git.showCommit(id)

    fun showCommitFile(path: String) = git.showCommitFile(path)

    fun historyBack() = git.historyBack()

    fun revertCommit(id: String) = git.revert(id)

    fun openStashes() = git.openStashes()

    fun stash(message: String) = git.stash(message)

    fun applyStash(index: Int, drop: Boolean) = git.applyStash(index, drop)

    fun dropStash(index: Int) = git.dropStash(index)

    fun openRemotes() = git.openRemotes()

    fun setRemote(name: String, url: String) = git.setRemote(name, url)

    fun removeRemote(name: String) = git.removeRemote(name)

    fun openTags() = git.openTags()

    fun createTag(name: String, message: String) = git.createTag(name, message)

    fun deleteTag(name: String) = git.deleteTag(name)

    fun closeGitSheet() = git.closeSheet()

    // ---- nativeforge.json (WorkspaceConfig) ----

    /** Turns read-only mode on (after saving pending edits) or off. */
    fun setReadOnly(enabled: Boolean) = config.setReadOnly(enabled)

    /** Applies changes made in the Build settings dialog. */
    fun updateConfig(transform: (ProjectConfig) -> ProjectConfig) = config.update(transform)

    /**
     * Re-reads nativeforge.json, then runs [then] (opening a dialog), so a dialog shows the file
     * as it is now, also after a terminal or git changed it. An invalid file keeps the last values.
     */
    fun refreshConfig(then: () -> Unit) = config.refreshThen(then)

    // ---- Build, run and libraries (WorkspaceBuild) ----

    /** Saves, re-reads nativeforge.json, installs missing packages, builds, and optionally runs the program. */
    fun build(runAfterBuild: Boolean, onRun: (Project, BuildArtifact) -> Unit) = builds.build(runAfterBuild, onRun)

    /** Builds every target of a CMake project, then hands its build folder to [onReady] to run the tests. */
    fun buildTests(onReady: (Project, File) -> Unit) = builds.buildTests(onReady)

    /** The programs CMake reported at the last configure, or null before the first one. */
    suspend fun cmakePrograms(): List<CMakeProgram>? = builds.cmakePrograms()

    /** Remembers the CMake target whose program runs ("" lets NativeForge pick). */
    fun setRunTarget(target: String) = builds.setRunTarget(target)

    fun cancelBuild() = builds.cancel()

    /** Deletes the outputs of earlier builds so the next one compiles everything. */
    fun cleanBuild() = builds.clean()

    fun openDiagnostic(diagnostic: Diagnostic) = builds.openDiagnostic(diagnostic)

    /** Shows why a graphical program closed right after starting, when the runner reported it. */
    fun reportStartError(error: String?) = builds.reportStartError(error)

    /** Appends the app's recent log (including the program's process) to the output panel. */
    fun showProgramLog(read: () -> List<String>) = builds.showProgramLog(read)

    /** Every package the project could use: bundled Android libraries first, then Termux. */
    fun loadCatalog() = builds.loadCatalog()

    /** Replaces the project's libraries and extra flags; missing packages are installed on the next build. */
    fun updateLibraries(packages: List<String>, compilerFlags: List<String>, linkerFlags: List<String>) =
        builds.updateLibraries(packages, compilerFlags, linkerFlags)

    fun togglePanel() = builds.togglePanel()

    fun hidePanel() = builds.hidePanel()

    // ---- Search in project (WorkspaceSearch) ----

    /** Searches every text file of the project (unsaved editor text included), after a short pause for typing. */
    fun searchInProject(query: SearchQuery) = projectSearch.search(query)

    fun setSearchReplacement(text: String) = projectSearch.setReplacement(text)

    /** Opens a search result in the focused editor and selects the match. */
    fun openSearchMatch(file: File, match: SearchMatch) = projectSearch.openMatch(file, match)

    /** Replaces every match of the current search in the files of the result. */
    fun replaceInProject() = projectSearch.replaceAll()

    // ---- Messages and lifecycle ----

    fun showMessage(message: String) = _state.update { it.copy(message = message) }

    fun consumeMessage() = _state.update { it.copy(message = null) }

    override fun onCleared() {
        intel.stop()
        // Persist unsaved edits when the screen goes away (never in read-only mode: see save()).
        if (_state.value.readOnly) return
        documents.forEach { (path, document) ->
            if (path in _state.value.dirtyFiles) runCatching { SafeFiles.writeTextAtomically(File(path), document.text()) }
        }
    }

    private companion object {
        const val TAG = "Workspace"
        const val AUTO_SAVE_DELAY_MS = 1_500L
    }
}
