package io.nativeforge.app.ui.workspace

import io.nativeforge.app.intel.IntelStatus
import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.codeintel.ReferenceList
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.vcs.FileChange
import io.nativeforge.core.vcs.GitStatus
import java.io.File

/** A row of the project file tree. [relativePath] uses '/' separators, as git does. */
typealias FileNode = io.nativeforge.core.project.tree.FileNode

/** A file's changes shown in the diff viewer. */
data class DiffView(val path: String, val change: FileChange?, val text: String)

enum class BuildStatus { IDLE, RUNNING, SUCCEEDED, FAILED }

data class WorkspaceUiState(
    val project: Project? = null,
    val files: List<FileNode> = emptyList(),
    val openFiles: List<String> = emptyList(),
    val activeFile: String? = null,
    val dirtyFiles: Set<String> = emptySet(),
    val buildStatus: BuildStatus = BuildStatus.IDLE,
    val diagnostics: List<Diagnostic> = emptyList(),
    val panelVisible: Boolean = false,
    val message: String? = null,
    /** Folders open in the explorer, as relative paths. */
    val expandedDirs: Set<String> = setOf("src", "include", "assets"),
    /** Null when the project is not a git repository. */
    val git: GitStatus? = null,
    /** A git operation in progress ("Pulling…"), or null. */
    val gitBusy: String? = null,
    val diff: DiffView? = null,
    /** File shown in the asset viewer (image, sound, 3D model, font), or null. */
    val assetFile: File? = null,
    /** File open in the right-hand split editor, or null when the editor is not split. */
    val splitFile: String? = null,
    val splitOpen: Boolean = false,
    /** True when the split editor has the focus (commands and opened files go there). */
    val splitFocused: Boolean = false,
    /** Live clangd error/warning counts for the active file. */
    val liveErrors: Int = 0,
    val liveWarnings: Int = 0,
    val intelStatus: IntelStatus = IntelStatus.Off,
    /** Text shown by "Show type and documentation", or null. */
    val hoverText: String? = null,
    /** "Find references" results for a symbol, or null when the list is closed. */
    val references: ReferencesView? = null,
)

/** The references of [symbol] listed by "Find references". */
data class ReferencesView(val symbol: String, val list: ReferenceList)
