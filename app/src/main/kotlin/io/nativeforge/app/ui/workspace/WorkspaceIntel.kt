package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.app.intel.IntelStatus
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.core.codeintel.ClangFormatter
import io.nativeforge.core.codeintel.ClangdSession
import io.nativeforge.core.codeintel.CodeIntelOptions
import io.nativeforge.core.codeintel.ReferenceResults
import io.nativeforge.core.codeintel.TextEdits
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.lsp.DiagnosticSeverity
import io.nativeforge.core.lsp.DocumentUri
import io.nativeforge.core.lsp.SignatureHelp
import io.nativeforge.core.packages.PackageManager
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.tree.ProjectFiles
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.toolchain.Toolchain
import io.nativeforge.core.usecases.BuildProjectUseCase
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/**
 * Code intelligence for the workspace: keeps clangd ([WorkspaceHost.intel]) running with the
 * project's flags and libraries, and the editor commands built on it (go to definition, hover,
 * rename symbol) plus clang-format.
 */
internal class WorkspaceIntel(
    private val host: WorkspaceHost,
    private val settings: StateFlow<AppSettings>,
    private val toolchain: Toolchain,
    private val buildProject: BuildProjectUseCase,
    private val packageManager: PackageManager,
) {
    private val state get() = host.state
    private val strings get() = host.strings
    private val intel get() = host.intel
    private val formatter get() = ClangFormatter(toolchain.clangFormat, toolchain.environment(), execPolicy = toolchain.execPolicy)

    /**
     * What clangd was last started with: the project's settings and the installed libraries it
     * uses (their include folders end up in the compilation database). Null when clangd is off.
     */
    private var inputs: Pair<ProjectConfig, List<NativeDependency>>? = null

    /** clangd was started for a project the user had not trusted yet, without its flags and `.clangd` file. */
    private var startedUntrusted = false

    /** Last code intelligence and clang-tidy switches seen in Settings. */
    private var switches: Pair<Boolean, Boolean>? = null

    /**
     * The libraries or flags changed while a build ran (it installed missing libraries): clangd
     * restarts once the build ended ([buildFinished]), with the compilation database the build
     * left (CMake writes its own while configuring), instead of in the middle of it.
     */
    private var restartAfterBuild = false

    /** The deferred restart also rebuilds the index (the libraries changed, not only flags). */
    private var clearIndexAfterBuild = false

    // ---- clangd lifecycle ----

    /**
     * Starts clangd for the project when enabled in Settings and installed. With [clearIndex],
     * the project's background index is rebuilt as well.
     */
    fun start(clearIndex: Boolean = false) {
        val project = host.project ?: return
        val current = settings.value
        inputs = null
        if (!current.codeIntelligence) {
            intel.stop()
            return
        }
        // The request a build would use, so clangd sees the same flags and headers.
        val request = buildProject.request(project)
        inputs = project.config to request.dependencies
        startedUntrusted = !request.trusted
        // Threads and the background index follow the cores and the free memory. In the
        // background (Settings or Packages on top) clangd starts when the workspace is back.
        intel.restart(request, CodeIntelOptions.forDevice(clangTidy = current.clangTidy), clearIndex)
    }

    /**
     * "Reanalyze project": clangd starts over with the installed libraries and the current
     * flags, parses every open file and the project headers they include again, and rebuilds
     * the project index. Fixes stale "file not found" errors in files other than the one being
     * edited, e.g. after a library was installed.
     */
    fun reanalyze() {
        if (host.project == null) return
        if (!settings.value.codeIntelligence) return host.showMessage(strings.get(R.string.editor_intel_off))
        restartAfterBuild = false
        clearIndexAfterBuild = false
        start(clearIndex = true)
        val status = intel.status.value
        host.showMessage(
            if (status is IntelStatus.Unavailable) strings.get(R.string.editor_clangd_unavailable, status.reason)
            else strings.get(R.string.workspace_reanalyzing),
        )
    }

    /**
     * Restarts clangd when the project's libraries or flags differ from the ones it runs with,
     * e.g. a missing library was installed (by a build, the Libraries dialog or the Packages
     * screen): its headers are then found without reopening the project. Cheap otherwise.
     */
    fun refresh() {
        val started = inputs ?: return
        val project = host.project ?: return
        val current = project.config to buildProject.request(project).dependencies
        // clangd itself comes with the clang package: retry once it was installed.
        val clangdArrived = intel.status.value is IntelStatus.Unavailable && toolchain.clangd.isFile
        if (current == started && !clangdArrived) return
        // New libraries: their symbols belong in the index too, not only in the open files.
        val librariesChanged = current.second != started.second
        if (state.value.buildStatus == BuildStatus.RUNNING) {
            restartAfterBuild = true
            clearIndexAfterBuild = clearIndexAfterBuild || librariesChanged
            return
        }
        start(clearIndex = librariesChanged)
    }

    /**
     * A build ended (succeeded, failed or was cancelled). Restarts clangd when libraries were
     * installed during it, or when the user trusted the project to build it; otherwise only rewrites the compilation database (CMake may have
     * written a more exact one).
     */
    fun buildFinished() {
        val trustedNow = startedUntrusted && inputs != null && host.project?.let { buildProject.request(it).trusted } == true
        if (restartAfterBuild || trustedNow) {
            val clearIndex = clearIndexAfterBuild
            restartAfterBuild = false
            clearIndexAfterBuild = false
            start(clearIndex)
        } else {
            intel.refreshDatabase()
        }
    }

    /**
     * Follows installs and uninstalls. The package manager publishes its installed list once at
     * the end of each one, so this neither polls nor restarts clangd for every package.
     */
    fun watchInstalledPackages() {
        host.scope.launch {
            packageManager.installed.collect { refresh() }
        }
    }

    /** Settings changed (code intelligence or clang-tidy toggled): restart clangd if needed. */
    fun applySettings(enabled: Boolean, clangTidy: Boolean) {
        val key = enabled to clangTidy
        if (switches == null) { switches = key; return }
        if (switches == key) return
        switches = key
        start()
    }

    /** Publishes clangd's error and warning counts for the focused file. */
    fun refreshLiveCounts() {
        val path = host.focusedEditor.document?.path
        val list = path?.let { intel.diagnostics.value[it] }.orEmpty()
        state.update {
            it.copy(
                liveErrors = list.count { d -> d.severity == DiagnosticSeverity.ERROR },
                liveWarnings = list.count { d -> d.severity == DiagnosticSeverity.WARNING },
            )
        }
    }

    // ---- Editor commands ----

    /** F12: opens the definition of the symbol under the caret. */
    fun goToDefinition() {
        val controller = host.focusedEditor
        val document = controller.document ?: return
        val position = controller.caretPosition() ?: return
        if (!ClangdSession.supports(File(document.path))) return host.showMessage(strings.get(R.string.editor_definition_c_only))
        if (intel.status.value != IntelStatus.Ready) return host.showMessage(unavailableMessage())
        host.scope.launch {
            val target = intel.definition(document.path, document.text(), position).firstOrNull()
            val file = target?.file ?: return@launch host.showMessage(strings.get(R.string.editor_no_definition, controller.wordAtCaret()))
            val inProject = host.project?.root?.let { ProjectFiles.contains(it, file) } == true
            if (!inProject) {
                // Library or system header: open read-only would need more UI; show where it is.
                host.showMessage(strings.get(R.string.editor_defined_outside, file.name, target.range.start.line + 1))
                return@launch
            }
            val line = target.range.start.line + 1
            val column = target.range.start.character + 1
            if (file.path == controller.document?.path) {
                controller.goTo(line, column)
            } else {
                host.showFile(file, inSplit = controller === host.splitEditor)?.goTo(line, column)
            }
        }
    }

    /** Ctrl+Shift+I: shows the type and documentation of the symbol under the caret. */
    fun showHover() {
        val controller = host.focusedEditor
        val document = controller.document ?: return
        val position = controller.caretPosition() ?: return
        if (intel.status.value != IntelStatus.Ready) return host.showMessage(unavailableMessage())
        host.scope.launch {
            val text = intel.hover(document.path, document.text(), position)
            if (text.isNullOrBlank()) host.showMessage(strings.get(R.string.editor_nothing_to_show)) else state.update { it.copy(hoverText = text.trim()) }
        }
    }

    fun dismissHover() = state.update { it.copy(hoverText = null) }

    /** Shift+F12: lists every place the symbol under the caret is used, grouped by file. */
    fun findReferences() {
        val controller = host.focusedEditor
        val document = controller.document ?: return
        val root = host.project?.root ?: return
        if (!ClangdSession.supports(File(document.path))) return host.showMessage(strings.get(R.string.editor_references_c_only))
        if (intel.status.value != IntelStatus.Ready) return host.showMessage(unavailableMessage())
        val position = controller.caretPosition() ?: return
        val symbol = controller.wordAtCaret()
        host.scope.launch {
            val locations = host.whileBusy(strings.get(R.string.progress_finding_references)) { intel.references(document.path, document.text(), position) }
                ?: return@launch host.showMessage(strings.get(R.string.editor_references_failed))
            // Open files may have unsaved edits: clangd answered for that text.
            val paths = locations.mapNotNull { it.file?.absolutePath }.toSet()
            val texts = host.documents.filterKeys { it in paths }.mapValues { it.value.text() }
            val list = withContext(host.io) { ReferenceResults.build(locations, root, textOf = { texts[it.path] }) }
            if (list.totalMatches == 0) {
                host.showMessage(strings.get(R.string.editor_no_references, symbol.ifEmpty { "?" }))
            } else {
                state.update { it.copy(references = ReferencesView(symbol, list)) }
            }
        }
    }

    fun dismissReferences() = state.update { it.copy(references = null) }

    // ---- Parameter hints ----

    /**
     * Parameter hints for the call around the caret, or null when hidden. Apart from the screen
     * state: they change while typing, and only the small hints bar should recompose then.
     */
    private val _signatureHelp = MutableStateFlow<SignatureHelp?>(null)
    val signatureHelp: StateFlow<SignatureHelp?> = _signatureHelp.asStateFlow()

    /** Hints are showing or about to: later edits and caret moves update them. */
    private var hintsActive = false
    private var hintsJob: Job? = null

    /**
     * An edit or caret move in [controller]: [opened] when the user just typed a call's `(` or a
     * `,` between its arguments. Opens the hints (when on in Settings), or updates the ones
     * showing for the new caret position; they close once the caret left the call.
     */
    fun signatureHelpTrigger(controller: CodeEditorController, opened: Boolean) {
        if (opened) {
            if (!settings.value.parameterHints || !settings.value.codeIntelligence) return
            hintsActive = true
        } else if (!hintsActive) {
            return
        }
        requestSignatureHelp(controller, HINT_DELAY_MS, explicit = false)
    }

    /** Ctrl+Shift+Space or the toolbar: shows the hints for the call around the caret. */
    fun showParameterHints() {
        val controller = host.focusedEditor
        val document = controller.document ?: return
        if (!ClangdSession.supports(File(document.path))) return host.showMessage(strings.get(R.string.editor_parameter_hints_c_only))
        if (intel.status.value != IntelStatus.Ready) return host.showMessage(unavailableMessage())
        hintsActive = true
        requestSignatureHelp(controller, 0, explicit = true)
    }

    fun dismissParameterHints() {
        hintsActive = false
        hintsJob?.cancel()
        hintsJob = null
        _signatureHelp.value = null
    }

    private fun requestSignatureHelp(controller: CodeEditorController, delayMs: Long, explicit: Boolean) {
        hintsJob?.cancel()
        hintsJob = host.scope.launch {
            if (delayMs > 0) delay(delayMs)
            val document = controller.document
            val position = controller.caretPosition()
            val help = if (document == null || position == null || intel.status.value != IntelStatus.Ready || !ClangdSession.supports(File(document.path))) {
                null
            } else {
                intel.signatureHelp(document.path, document.text(), position)
            }
            if (help == null) {
                hintsActive = false
                _signatureHelp.value = null
                if (explicit) host.showMessage(strings.get(R.string.editor_no_parameter_hints))
            } else {
                _signatureHelp.value = help
            }
        }
    }

    /** F2: renames the symbol under the caret in every project file that uses it. */
    fun renameSymbol(newName: String) {
        if (host.refuseIfReadOnly()) return
        val controller = host.focusedEditor
        val document = controller.document ?: return
        val position = controller.caretPosition() ?: return
        val name = newName.trim()
        if (!IDENTIFIER.matches(name)) return host.showMessage(strings.get(R.string.editor_invalid_identifier, name))
        if (intel.status.value != IntelStatus.Ready) return host.showMessage(unavailableMessage())
        val root = host.project?.root ?: return
        host.scope.launch {
            val edit = host.whileBusy(strings.get(R.string.progress_renaming_symbol)) { intel.rename(document.path, document.text(), position, name) }
            if (edit == null || edit.changes.isEmpty()) return@launch host.showMessage(strings.get(R.string.editor_cannot_rename_symbol))
            var files = 0
            edit.changes.forEach { (uri, edits) ->
                val file = DocumentUri.toFile(uri) ?: return@forEach
                if (!ProjectFiles.contains(root, file)) return@forEach
                files++
                val shown = host.editorShowing(file.path)
                val open = host.documents[file.path]
                when {
                    shown != null -> shown.applyEdits(edits)
                    open != null -> {
                        // Open in a background tab, maybe with unsaved edits: clangd computed the
                        // edits against that text, so they apply to it, not to the file on disk.
                        val text = TextEdits.apply(open.text(), edits)
                        host.documents[file.path] = EditorDocument(file.path, text)
                        state.update { it.copy(dirtyFiles = it.dirtyFiles + file.path) }
                        intel.textChanged(file.path) { text }
                        host.save(file.path)
                    }
                    else -> withContext(host.io) {
                        SafeFiles.writeTextAtomically(file, TextEdits.apply(file.readText(), edits))
                    }
                }
            }
            host.showMessage(strings.get(R.string.editor_renamed_symbol, name, strings.plural(R.plurals.common_file_count, files, files)))
        }
    }

    /** Shift+Alt+F: formats the focused file with clang-format. */
    fun formatDocument(quiet: Boolean = false) {
        if (host.refuseIfReadOnly()) return
        val controller = host.focusedEditor
        val document = controller.document ?: return
        host.scope.launch { formatInPlace(controller, document, quiet) }
    }

    /** Formats [document] shown in [controller]; true when clang-format ran. */
    suspend fun formatInPlace(controller: CodeEditorController, document: EditorDocument, quiet: Boolean): Boolean {
        if (host.readOnly) return false
        val file = File(document.path)
        if (!ClangdSession.supports(file)) {
            if (!quiet) host.showMessage(strings.get(R.string.editor_format_c_only))
            return false
        }
        val root = host.project?.root ?: return false
        val current = settings.value
        val result = host.whileBusy(strings.get(R.string.progress_formatting)) {
            withContext(host.io) {
                runCatching { formatter.format(document.text(), file, root, current.formatStyle, host.state.value.tabWidth(current.editor.tabWidth)) }
            }
        }
        result.onSuccess { replacements ->
            if (replacements.isNotEmpty()) controller.applyReplacements(replacements.map { Triple(it.offset, it.length, it.text) })
            if (!quiet) host.showMessage(strings.get(if (replacements.isEmpty()) R.string.editor_already_formatted else R.string.editor_formatted))
        }.onFailure { if (!quiet) host.showMessage(it.message ?: strings.get(R.string.editor_clang_format_failed)) }
        return result.isSuccess
    }

    private fun unavailableMessage(): String = when (val status = intel.status.value) {
        IntelStatus.Off -> strings.get(R.string.editor_intel_off)
        IntelStatus.Starting -> strings.get(R.string.editor_clangd_starting)
        is IntelStatus.Unavailable -> strings.get(R.string.editor_clangd_unavailable, status.reason)
        IntelStatus.Ready -> ""
    }

    private companion object {
        val IDENTIFIER = Regex("[A-Za-z_][A-Za-z0-9_]*")

        /** Pause after a key or caret move before clangd is asked for parameter hints again. */
        const val HINT_DELAY_MS = 120L
    }
}
