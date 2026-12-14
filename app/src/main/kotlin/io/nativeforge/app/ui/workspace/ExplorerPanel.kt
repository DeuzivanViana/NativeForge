package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.NoteAdd
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.CreateNewFolder
import androidx.compose.material.icons.filled.Download
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Remove
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.UnfoldLess
import androidx.compose.material.icons.filled.Upload
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfConfirmDialog
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.SectionHeader
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.LocalAppPalette
import io.nativeforge.core.vcs.FileChange
import io.nativeforge.core.vcs.GitStatus
import io.nativeforge.core.vcs.RepoState
import java.io.File

private enum class ExplorerTab { FILES, CHANGES }

/** Pending name prompt of the explorer. */
private sealed interface NamePrompt {
    data class NewFile(val parent: String) : NamePrompt
    data class NewFolder(val parent: String) : NamePrompt
    data class Rename(val node: FileNode) : NamePrompt
}

/**
 * Side panel of the workspace: the file tree and, in a second tab, the git changes with
 * staging, commit, pull, push and the git tools (branches, history, stashes, remotes, tags).
 * The Changes tab stays out of the way until it is opened.
 */
@Composable
fun ExplorerPanel(
    projectName: String,
    state: WorkspaceUiState,
    viewModel: WorkspaceViewModel,
    onFileOpened: () -> Unit,
    modifier: Modifier = Modifier,
    onSearch: () -> Unit = {},
) {
    var tab by rememberSaveable { mutableStateOf(ExplorerTab.FILES) }
    var prompt by remember { mutableStateOf<NamePrompt?>(null) }
    var pendingDelete by remember { mutableStateOf<FileNode?>(null) }
    val git = state.git

    Column(modifier.fillMaxSize()) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            ExplorerTitle(projectName, git?.branch ?: git?.let { "main" }, git?.changes?.size ?: 0, Modifier.weight(1f))
            ToolbarIconButton(Icons.AutoMirrored.Filled.NoteAdd, stringResource(R.string.workspace_new_file), { prompt = NamePrompt.NewFile("") })
            ToolbarIconButton(Icons.Filled.CreateNewFolder, stringResource(R.string.explorer_new_folder), { prompt = NamePrompt.NewFolder("") })
            ToolbarIconButton(Icons.Filled.UnfoldLess, stringResource(R.string.explorer_collapse_all), viewModel::collapseAll)
            ToolbarIconButton(Icons.Filled.Refresh, stringResource(R.string.explorer_refresh), viewModel::refreshFiles)
        }
        Row(Modifier.fillMaxWidth().height(30.dp).padding(horizontal = 8.dp)) {
            TabLabel(stringResource(R.string.explorer_tab_files), tab == ExplorerTab.FILES) { tab = ExplorerTab.FILES }
            val count = git?.changes?.size ?: 0
            TabLabel(if (count > 0) stringResource(R.string.explorer_tab_changes_count, count) else stringResource(R.string.explorer_tab_changes), tab == ExplorerTab.CHANGES) { tab = ExplorerTab.CHANGES }
        }
        HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
        SearchEntry(onSearch)
        when (tab) {
            ExplorerTab.FILES -> FileTree(
                nodes = state.files,
                expanded = state.expandedDirs,
                activeFile = state.activeFile,
                dirtyFiles = state.dirtyFiles,
                changes = git?.changes.orEmpty(),
                actions = FileTreeActions(
                    onOpen = { viewModel.openFile(it); onFileOpened() },
                    onToggle = viewModel::toggleDirectory,
                    onNewFile = { prompt = NamePrompt.NewFile(it) },
                    onNewFolder = { prompt = NamePrompt.NewFolder(it) },
                    onRename = { prompt = NamePrompt.Rename(it) },
                    onDelete = { pendingDelete = it },
                    onShowChanges = viewModel::showDiff,
                    onIgnore = if (git != null) { node -> viewModel.addToGitignore(node.relativePath, node.isDirectory) } else null,
                ),
                modifier = Modifier.weight(1f),
            )
            ExplorerTab.CHANGES -> ChangesPanel(state, viewModel, Modifier.weight(1f))
        }
    }

    prompt?.let { current ->
        val (title, initial, confirm) = when (current) {
            is NamePrompt.NewFile -> Triple(stringResource(R.string.workspace_new_file), current.parent.withSlash(), stringResource(R.string.action_create))
            is NamePrompt.NewFolder -> Triple(stringResource(R.string.explorer_new_folder), current.parent.withSlash(), stringResource(R.string.action_create))
            is NamePrompt.Rename -> Triple(stringResource(R.string.explorer_rename_title, current.node.file.name), current.node.file.name, stringResource(R.string.explorer_rename))
        }
        var value by remember(current) { mutableStateOf(initial) }
        NfDialog(
            title = title,
            onDismiss = { prompt = null },
            maxWidth = 440.dp,
            actions = {
                DialogSecondaryButton(stringResource(R.string.action_cancel)) { prompt = null }
                DialogPrimaryButton(confirm, onClick = {
                    prompt = null
                    when (current) {
                        is NamePrompt.NewFile -> viewModel.createFile(value)
                        is NamePrompt.NewFolder -> viewModel.createFolder(value)
                        is NamePrompt.Rename -> viewModel.rename(current.node.file, value)
                    }
                    if (current is NamePrompt.NewFile) onFileOpened()
                }, enabled = value.isNotBlank() && !value.endsWith("/"))
            },
        ) {
            NfTextField(
                value = value,
                onValueChange = { value = it },
                label = if (current is NamePrompt.Rename) stringResource(R.string.explorer_new_name) else stringResource(R.string.workspace_new_file_path),
                placeholder = if (current is NamePrompt.NewFolder) "assets/sprites" else "src/player.cpp",
                supportingText = when (current) {
                    is NamePrompt.Rename -> null
                    else -> stringResource(R.string.workspace_new_file_hint)
                },
                monospace = true,
                modifier = Modifier.padding(14.dp),
            )
        }
    }

    pendingDelete?.let { node ->
        NfConfirmDialog(
            title = stringResource(R.string.explorer_delete_title, node.file.name),
            message = if (node.isDirectory) stringResource(R.string.explorer_delete_folder_message) else stringResource(R.string.explorer_delete_file_message),
            confirmLabel = stringResource(R.string.action_delete),
            destructive = true,
            onConfirm = { viewModel.delete(node.file); pendingDelete = null },
            onDismiss = { pendingDelete = null },
        )
    }
}

private fun String.withSlash() = if (isEmpty()) "" else "$this/"

@Composable
private fun TabLabel(text: String, selected: Boolean, onClick: () -> Unit) {
    Column(Modifier.clickable(onClick = onClick).padding(horizontal = 6.dp), verticalArrangement = Arrangement.Bottom) {
        Text(
            text,
            style = MaterialTheme.typography.labelMedium,
            color = if (selected) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.onSurfaceVariant,
            fontWeight = if (selected) FontWeight.Medium else FontWeight.Normal,
            modifier = Modifier.padding(top = 6.dp, bottom = 5.dp),
        )
        Box(
            Modifier.width(if (selected) 24.dp else 0.dp).height(2.dp)
                .background(if (selected) MaterialTheme.colorScheme.primary else Color.Transparent),
        )
    }
}

/**
 * Branch bar with pull/push and a menu of git tools, the merge banner, the commit box, and the
 * staged and unstaged changes. Shows an "Initialize" button when the project has no repository.
 */
@Composable
private fun ChangesPanel(state: WorkspaceUiState, viewModel: WorkspaceViewModel, modifier: Modifier) {
    val git = state.git
    val busy = state.gitBusy != null
    var message by rememberSaveable { mutableStateOf("") }
    var amend by rememberSaveable { mutableStateOf(false) }
    var confirmAbort by remember { mutableStateOf(false) }
    var confirmUndo by remember { mutableStateOf(false) }

    // "Undo last commit" hands its message back to the commit box.
    LaunchedEffect(state.gitCommitDraft) {
        state.gitCommitDraft?.let { draft ->
            if (message.isBlank()) message = draft
            viewModel.commitDraftShown()
        }
    }

    Column(modifier.fillMaxWidth()) {
        if (state.gitBusy != null) {
            Row(Modifier.fillMaxWidth().padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
                CircularProgressIndicator(Modifier.size(14.dp), strokeWidth = 2.dp)
                Spacer(Modifier.width(8.dp))
                Text(state.gitBusy, style = MaterialTheme.typography.bodySmall)
            }
        }
        if (git == null) {
            Column(Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    stringResource(R.string.git_not_a_repository),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                DialogPrimaryButton(stringResource(R.string.git_initialize), viewModel::initGit, enabled = !busy)
            }
            return@Column
        }
        BranchBar(git, busy, viewModel, onUndo = { confirmUndo = true })
        if (git.state != RepoState.NORMAL) MergeBanner(git, busy, onAbort = { confirmAbort = true })
        Column(Modifier.padding(horizontal = 10.dp, vertical = 6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            NfTextField(value = message, onValueChange = { message = it }, placeholder = stringResource(R.string.git_commit_message))
            Row(verticalAlignment = Alignment.CenterVertically) {
                val canCommit = !busy && (message.isNotBlank() || amend) &&
                    (git.hasChanges || amend || git.state != RepoState.NORMAL) && git.conflicts.isEmpty()
                DialogPrimaryButton(
                    when {
                        amend -> stringResource(R.string.git_amend_commit)
                        git.staged.isNotEmpty() -> stringResource(R.string.git_commit_staged, git.staged.size)
                        else -> stringResource(R.string.git_commit)
                    },
                    onClick = {
                        viewModel.commit(message, amend)
                        message = ""
                        amend = false
                    },
                    enabled = canCommit,
                )
                Spacer(Modifier.weight(1f))
                Row(
                    Modifier.clickable(enabled = !git.isEmpty) { amend = !amend }.padding(horizontal = 4.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    androidx.compose.material3.Checkbox(
                        checked = amend,
                        onCheckedChange = { amend = it },
                        enabled = !git.isEmpty,
                        modifier = Modifier.size(20.dp),
                    )
                    Spacer(Modifier.width(6.dp))
                    Text(stringResource(R.string.git_amend), style = MaterialTheme.typography.labelMedium)
                }
            }
        }
        HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
        if (!git.hasChanges) {
            Text(
                if (git.isEmpty) stringResource(R.string.git_no_commits) else stringResource(R.string.git_no_changes),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(12.dp),
            )
        }
        LazyColumn(Modifier.weight(1f)) {
            if (git.staged.isNotEmpty()) {
                item(key = "staged-header") {
                    SectionHeader(stringResource(R.string.git_staged_count, git.staged.size)) {
                        ToolbarIconButton(Icons.Filled.Remove, stringResource(R.string.git_unstage_all), { viewModel.unstage(listOf(".")) }, enabled = !busy)
                    }
                }
                items(git.staged.entries.toList(), key = { "s:" + it.key }) { (path, change) ->
                    ChangeRow(path, change, onOpen = { viewModel.showDiff(path) }) {
                        ToolbarIconButton(Icons.Filled.Remove, stringResource(R.string.git_unstage), { viewModel.unstage(listOf(path)) }, enabled = !busy)
                    }
                }
            }
            if (git.unstaged.isNotEmpty()) {
                item(key = "unstaged-header") {
                    SectionHeader(stringResource(R.string.git_changes_count, git.unstaged.size)) {
                        ToolbarIconButton(Icons.Filled.Add, stringResource(R.string.git_stage_all), { viewModel.stage(listOf(".")) }, enabled = !busy)
                    }
                }
                items(git.unstaged.entries.toList(), key = { "u:" + it.key }) { (path, change) ->
                    ChangeRow(path, change, onOpen = { viewModel.showDiff(path) }) {
                        val label = if (change == FileChange.CONFLICTING) R.string.git_mark_resolved else R.string.git_stage
                        ToolbarIconButton(
                            if (change == FileChange.CONFLICTING) Icons.Filled.Check else Icons.Filled.Add,
                            stringResource(label),
                            { viewModel.stage(listOf(path)) },
                            enabled = !busy,
                        )
                    }
                }
            }
        }
    }

    if (confirmAbort) {
        NfConfirmDialog(
            title = stringResource(R.string.git_abort_title),
            message = stringResource(R.string.git_abort_message),
            confirmLabel = stringResource(R.string.git_abort),
            destructive = true,
            onConfirm = { confirmAbort = false; viewModel.abortMerge() },
            onDismiss = { confirmAbort = false },
        )
    }
    if (confirmUndo) {
        NfConfirmDialog(
            title = stringResource(R.string.git_undo_title),
            message = stringResource(R.string.git_undo_message),
            confirmLabel = stringResource(R.string.git_undo),
            onConfirm = { confirmUndo = false; viewModel.undoLastCommit() },
            onDismiss = { confirmUndo = false },
        )
    }
}

/** Current branch (tap for the branch list), ahead/behind, pull, push and the git menu. */
@Composable
private fun BranchBar(git: GitStatus, busy: Boolean, viewModel: WorkspaceViewModel, onUndo: () -> Unit) {
    var menuOpen by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().padding(start = 10.dp, end = 2.dp), verticalAlignment = Alignment.CenterVertically) {
        Row(
            Modifier.weight(1f).clickable(enabled = !busy && !git.isEmpty, onClick = viewModel::openBranches).padding(vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                "⎇ " + (git.branch ?: "main"),
                style = MaterialTheme.typography.labelLarge,
                fontWeight = FontWeight.Medium,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f, fill = false),
            )
            val sync = buildString {
                if (git.ahead > 0) append(" ↑").append(git.ahead)
                if (git.behind > 0) append(" ↓").append(git.behind)
            }
            if (sync.isNotEmpty()) {
                Text(sync, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary, modifier = Modifier.padding(start = 4.dp))
            }
        }
        ToolbarIconButton(Icons.Filled.Download, stringResource(R.string.git_pull), viewModel::pull, enabled = !busy && !git.isEmpty)
        ToolbarIconButton(Icons.Filled.Upload, stringResource(R.string.git_push), { viewModel.push() }, enabled = !busy && !git.isEmpty)
        Box {
            ToolbarIconButton(Icons.Filled.MoreVert, stringResource(R.string.action_more), { menuOpen = true })
            DropdownMenu(expanded = menuOpen, onDismissRequest = { menuOpen = false }) {
                val item: @Composable (String, Boolean, () -> Unit) -> Unit = { text, enabled, action ->
                    DropdownMenuItem(
                        text = { Text(text, style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; action() },
                        enabled = enabled,
                        modifier = Modifier.height(36.dp),
                    )
                }
                val ready = !busy && !git.isEmpty
                item(stringResource(R.string.git_fetch), ready) { viewModel.fetch() }
                item(stringResource(R.string.git_branches_menu), ready, viewModel::openBranches)
                item(stringResource(R.string.git_history_menu), !git.isEmpty, viewModel::openHistory)
                item(stringResource(R.string.git_stashes_menu), ready, viewModel::openStashes)
                item(stringResource(R.string.git_remotes_menu), !busy, viewModel::openRemotes)
                item(stringResource(R.string.git_tags_menu), ready, viewModel::openTags)
                item(stringResource(R.string.git_undo_last_commit), ready && git.state == RepoState.NORMAL, onUndo)
                item(stringResource(R.string.git_sign_in), !busy, viewModel::requestGitSignIn)
            }
        }
    }
}

/** Shown while a merge, revert or cherry-pick waits for its conflicts to be resolved. */
@Composable
private fun MergeBanner(git: GitStatus, busy: Boolean, onAbort: () -> Unit) {
    val palette = LocalAppPalette.current
    Column(
        Modifier.fillMaxWidth().background(palette.warning.copy(alpha = 0.12f)).padding(horizontal = 12.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        val what = when (git.state) {
            RepoState.MERGING -> stringResource(R.string.git_state_merging)
            RepoState.REVERTING -> stringResource(R.string.git_state_reverting)
            RepoState.CHERRY_PICKING -> stringResource(R.string.git_state_cherry_picking)
            RepoState.REBASING -> stringResource(R.string.git_state_rebasing)
            else -> stringResource(R.string.git_state_other)
        }
        Text(what, style = MaterialTheme.typography.labelLarge, color = palette.warning)
        Text(
            if (git.conflicts.isEmpty()) stringResource(R.string.git_conflicts_resolved) else stringResource(R.string.git_conflicts_hint, git.conflicts.size),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        DialogSecondaryButton(stringResource(R.string.git_abort)) { if (!busy) onAbort() }
    }
}

@Composable
private fun ChangeRow(path: String, change: FileChange, onOpen: () -> Unit, action: @Composable () -> Unit) {
    val palette = LocalAppPalette.current
    Row(
        Modifier.fillMaxWidth().heightIn(min = 34.dp).clickable(onClick = onOpen).padding(start = 12.dp, end = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(File(path).name, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
            val parent = path.substringBeforeLast('/', "")
            if (parent.isNotEmpty()) {
                Text(parent, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1)
            }
        }
        Text(change.letter.toString(), style = MaterialTheme.typography.labelMedium, fontWeight = FontWeight.Bold, color = changeColor(change, palette))
        action()
    }
}

/** Unified diff of one file, coloured like a code review. */
@Composable
fun DiffDialog(diff: DiffView, onOpen: () -> Unit, onDiscard: () -> Unit, onDismiss: () -> Unit) {
    var confirmDiscard by remember { mutableStateOf(false) }
    NfDialog(
        title = File(diff.path).name,
        subtitle = diff.path,
        onDismiss = onDismiss,
        actions = {
            if (diff.change != null) DialogSecondaryButton(stringResource(R.string.git_discard_changes)) { confirmDiscard = true }
            DialogSecondaryButton(stringResource(R.string.action_close), onDismiss)
            DialogPrimaryButton(stringResource(R.string.git_open_file), onOpen)
        },
    ) {
        DiffLines(diff.text)
    }
    if (confirmDiscard) {
        NfConfirmDialog(
            title = stringResource(R.string.git_discard_title),
            message = stringResource(R.string.git_discard_message, diff.path),
            confirmLabel = stringResource(R.string.git_discard),
            destructive = true,
            onConfirm = { confirmDiscard = false; onDiscard() },
            onDismiss = { confirmDiscard = false },
        )
    }
}

/** A search-field look-alike that opens "Search in project" (no room for another icon in the header). */
@Composable
private fun SearchEntry(onClick: () -> Unit) {
    androidx.compose.material3.Surface(
        color = MaterialTheme.colorScheme.surfaceContainerLowest,
        shape = MaterialTheme.shapes.extraSmall,
        modifier = Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 6.dp).height(30.dp).clickable(onClick = onClick),
    ) {
        Row(Modifier.padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            androidx.compose.material3.Icon(
                Icons.Filled.Search,
                contentDescription = null,
                tint = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.size(16.dp),
            )
            Text(
                stringResource(R.string.search_title),
                style = MaterialTheme.typography.labelMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(start = 6.dp),
            )
        }
    }
}
