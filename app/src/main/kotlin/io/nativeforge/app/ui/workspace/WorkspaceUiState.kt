package io.nativeforge.app.ui.workspace

import io.nativeforge.app.intel.IntelStatus
import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.codeintel.ReferenceList
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.vcs.BranchInfo
import io.nativeforge.core.vcs.CommitDetails
import io.nativeforge.core.vcs.CommitInfo
import io.nativeforge.core.vcs.FileChange
import io.nativeforge.core.vcs.GitStatus
import io.nativeforge.core.vcs.RemoteInfo
import io.nativeforge.core.vcs.StashInfo
import io.nativeforge.core.vcs.TagInfo
import java.io.File

/** A row of the project file tree. [relativePath] uses '/' separators, as git does. */
typealias FileNode = io.nativeforge.core.project.tree.FileNode

/** A file's changes shown in the diff viewer. */
data class DiffView(val path: String, val change: FileChange?, val text: String)

/** A git dialog opened from the Changes tab, with what it shows. */
sealed interface GitSheet {
    data class Branches(val branches: List<BranchInfo>) : GitSheet

    /** The log; [details] is the commit open in it, [diff] a file of that commit. */
    data class History(
        val commits: List<CommitInfo>,
        val hasMore: Boolean,
        val details: CommitDetails? = null,
        val diff: DiffView? = null,
    val gitSheet: GitSheet? = null,
    val gitSignIn: GitSignInRequest? = null,
    /** A commit message to put back in the commit box (after "Undo last commit"), consumed by the panel. */
    val gitCommitDraft: String? = null,
    ) : GitSheet

    data class Stashes(val stashes: List<StashInfo>) : GitSheet
    data class Remotes(val remotes: List<RemoteInfo>) : GitSheet
    data class Tags(val tags: List<TagInfo>) : GitSheet
}

/**
 * The sign-in dialog for [host]: opened by the user, or because the server asked for
 * credentials, in which case [retry] runs the operation again after signing in.
 */
data class GitSignInRequest(
    val host: String,
    val username: String,
    val remembered: Boolean,
    val canRemember: Boolean,
    val retry: (() -> Unit)? = null,
)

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
    /** An editor command that is taking a while ("Finding references…"), or null. */
    val busy: String? = null,
    val diff: DiffView? = null,
    val gitSheet: GitSheet? = null,
    val gitSignIn: GitSignInRequest? = null,
    /** A commit message to put back in the commit box (after "Undo last commit"), consumed by the panel. */
    val gitCommitDraft: String? = null,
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
) {
    /** The project is in read-only mode: viewed and run, not edited (see [ProjectConfig.readOnly]). */
    val readOnly: Boolean get() = project?.config?.readOnly == true

    /** The open project's tab width; [default] is the one from Settings. */
    fun tabWidth(default: Int): Int = project?.config?.tabWidthOr(default) ?: default
}

/** The references of [symbol] listed by "Find references". */
data class ReferencesView(val symbol: String, val list: ReferenceList)
