package io.nativeforge.app.ui.workspace

import android.text.format.DateUtils
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.nativeforge.app.R
import io.nativeforge.core.ui.component.DenseRow
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfConfirmDialog
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.SectionHeader
import io.nativeforge.core.ui.component.SwitchRow
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.LocalAppPalette
import io.nativeforge.core.vcs.BranchInfo
import io.nativeforge.core.vcs.CommitDetails
import io.nativeforge.core.vcs.GitStatus
import io.nativeforge.core.vcs.RemoteInfo
import io.nativeforge.core.vcs.StashInfo
import io.nativeforge.core.vcs.TagInfo

/** The git dialog open in the Changes tab (branches, history, stashes, remotes, tags) and the sign-in dialog. */
@Composable
fun GitDialogs(state: WorkspaceUiState, viewModel: WorkspaceViewModel) {
    val busy = state.gitBusy != null
    when (val sheet = state.gitSheet) {
        is GitSheet.Branches -> BranchesDialog(sheet.branches, busy, viewModel)
        is GitSheet.History -> HistoryDialog(sheet, busy, viewModel)
        is GitSheet.Stashes -> StashesDialog(sheet.stashes, state.git, busy, viewModel)
        is GitSheet.Remotes -> RemotesDialog(sheet.remotes, busy, viewModel)
        is GitSheet.Tags -> TagsDialog(sheet.tags, busy, viewModel)
        null -> Unit
    }
    state.gitSignIn?.let { GitSignInDialog(it, viewModel) }
}

// ---- Branches ----

private sealed interface BranchPrompt {
    /** New branch starting at [from] (a branch name), or at the current commit. */
    data class Create(val from: String?) : BranchPrompt
    data class Rename(val branch: String) : BranchPrompt
}

@Composable
private fun BranchesDialog(branches: List<BranchInfo>, busy: Boolean, viewModel: WorkspaceViewModel) {
    var prompt by remember { mutableStateOf<BranchPrompt?>(null) }
    var pendingDelete by remember { mutableStateOf<BranchInfo?>(null) }
    var pendingMerge by remember { mutableStateOf<String?>(null) }
    val current = branches.firstOrNull { it.isCurrent }?.name
    NfDialog(
        title = stringResource(R.string.git_branches),
        subtitle = current?.let { stringResource(R.string.git_on_branch, it) },
        onDismiss = viewModel::closeGitSheet,
        actions = {
            DialogSecondaryButton(stringResource(R.string.git_fetch)) { viewModel.fetch() }
            DialogPrimaryButton(stringResource(R.string.git_new_branch), { prompt = BranchPrompt.Create(null) }, enabled = !busy && current != null)
        },
    ) {
        LazyColumn(Modifier.fillMaxWidth().heightIn(max = 460.dp)) {
            val (local, remote) = branches.partition { !it.isRemote }
            item { SectionHeader(stringResource(R.string.git_local_branches)) }
            if (local.isEmpty()) item { EmptyLine(stringResource(R.string.git_no_branches)) }
            items(local, key = { "l:" + it.name }) { branch ->
                BranchRow(branch, busy, onSwitch = { viewModel.checkoutBranch(branch.name) }, onMerge = { pendingMerge = branch.name },
                    onBranchFrom = { prompt = BranchPrompt.Create(branch.name) }, onRename = { prompt = BranchPrompt.Rename(branch.name) },
                    onDelete = { pendingDelete = branch })
            }
            if (remote.isNotEmpty()) {
                item { SectionHeader(stringResource(R.string.git_remote_branches)) }
                items(remote, key = { "r:" + it.name }) { branch ->
                    BranchRow(branch, busy, onSwitch = { viewModel.checkoutBranch(branch.name) }, onMerge = { pendingMerge = branch.name },
                        onBranchFrom = { prompt = BranchPrompt.Create(branch.name) }, onRename = null, onDelete = null)
                }
            }
        }
    }

    prompt?.let { p ->
        var name by remember(p) { mutableStateOf(if (p is BranchPrompt.Rename) p.branch else "") }
        var switchTo by remember(p) { mutableStateOf(true) }
        NfDialog(
            title = when (p) {
                is BranchPrompt.Create -> stringResource(R.string.git_new_branch)
                is BranchPrompt.Rename -> stringResource(R.string.git_rename_branch, p.branch)
            },
            subtitle = (p as? BranchPrompt.Create)?.let { stringResource(R.string.git_branch_from, it.from ?: current.orEmpty()) },
            onDismiss = { prompt = null },
            maxWidth = 440.dp,
            actions = {
                DialogSecondaryButton(stringResource(R.string.action_cancel)) { prompt = null }
                DialogPrimaryButton(stringResource(if (p is BranchPrompt.Rename) R.string.explorer_rename else R.string.action_create), {
                    when (p) {
                        is BranchPrompt.Create -> viewModel.createBranch(name, p.from, switchTo)
                        is BranchPrompt.Rename -> viewModel.renameBranch(p.branch, name)
                    }
                    prompt = null
                }, enabled = name.isNotBlank() && !name.contains(' '))
            },
        ) {
            Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                NfTextField(name, { name = it.replace(' ', '-') }, label = stringResource(R.string.git_branch_name), placeholder = "feature/menu", monospace = true)
                if (p is BranchPrompt.Create) SwitchRow(stringResource(R.string.git_switch_to_branch), switchTo, { switchTo = it })
            }
        }
    }

    pendingMerge?.let { name ->
        NfConfirmDialog(
            title = stringResource(R.string.git_merge_title, name),
            message = stringResource(R.string.git_merge_message, name, current.orEmpty()),
            confirmLabel = stringResource(R.string.git_merge),
            onConfirm = { viewModel.mergeBranch(name); pendingMerge = null },
            onDismiss = { pendingMerge = null },
        )
    }

    pendingDelete?.let { branch ->
        NfConfirmDialog(
            title = stringResource(R.string.git_delete_branch_title, branch.name),
            message = stringResource(if (branch.isMerged) R.string.git_delete_branch_message else R.string.git_delete_unmerged_branch_message),
            confirmLabel = stringResource(R.string.action_delete),
            destructive = true,
            onConfirm = { viewModel.deleteBranch(branch.name, force = !branch.isMerged); pendingDelete = null },
            onDismiss = { pendingDelete = null },
        )
    }
}

@Composable
private fun BranchRow(
    branch: BranchInfo,
    busy: Boolean,
    onSwitch: () -> Unit,
    onMerge: () -> Unit,
    onBranchFrom: () -> Unit,
    onRename: (() -> Unit)?,
    onDelete: (() -> Unit)?,
) {
    var menu by remember { mutableStateOf(false) }
    val tracking = buildList {
        branch.upstream?.let { add("→ $it") }
        if (branch.ahead > 0) add("↑${branch.ahead}")
        if (branch.behind > 0) add("↓${branch.behind}")
        branch.lastCommit?.let { add(it.message) }
    }.joinToString("  ")
    Box {
        DenseRow(
            title = branch.name,
            subtitle = tracking.ifEmpty { null },
            icon = if (branch.isCurrent) Icons.Filled.Check else null,
            iconTint = MaterialTheme.colorScheme.primary,
            selected = branch.isCurrent,
            onClick = { if (!busy) menu = true },
            trailing = { ToolbarIconButton(Icons.Filled.MoreVert, stringResource(R.string.action_more), { menu = true }, enabled = !busy) },
        )
        DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
            val item: @Composable (String, () -> Unit) -> Unit = { text, action ->
                DropdownMenuItem(text = { Text(text, style = MaterialTheme.typography.bodyMedium) }, onClick = { menu = false; action() })
            }
            if (!branch.isCurrent) item(stringResource(R.string.git_switch)) { onSwitch() }
            if (!branch.isCurrent) item(stringResource(R.string.git_merge_into_current)) { onMerge() }
            item(stringResource(R.string.git_new_branch_from_here)) { onBranchFrom() }
            onRename?.let { item(stringResource(R.string.explorer_rename)) { it() } }
            if (!branch.isCurrent) onDelete?.let { item(stringResource(R.string.action_delete)) { it() } }
        }
    }
}

// ---- History ----

@Composable
private fun HistoryDialog(sheet: GitSheet.History, busy: Boolean, viewModel: WorkspaceViewModel) {
    val details = sheet.details
    val diff = sheet.diff
    var confirmRevert by remember { mutableStateOf<CommitDetails?>(null) }
    val clipboard = LocalClipboardManager.current
    NfDialog(
        title = when {
            diff != null -> diff.path.substringAfterLast('/')
            details != null -> details.commit.message
            else -> stringResource(R.string.git_history)
        },
        subtitle = when {
            diff != null -> diff.path
            details != null -> "${details.commit.shortId} · ${details.commit.author}"
            else -> null
        },
        onDismiss = viewModel::closeGitSheet,
        actions = {
            if (details != null || diff != null) DialogSecondaryButton(stringResource(R.string.action_back), viewModel::historyBack)
            if (details != null && diff == null) {
                DialogSecondaryButton(stringResource(R.string.git_copy_id)) { clipboard.setText(AnnotatedString(details.commit.id)) }
                DialogPrimaryButton(stringResource(R.string.git_revert), { confirmRevert = details }, enabled = !busy && details.parents.size == 1)
            }
            if (details == null && sheet.hasMore) DialogPrimaryButton(stringResource(R.string.git_load_more), viewModel::loadMoreHistory)
        },
    ) {
        when {
            diff != null -> DiffLines(diff.text)
            details != null -> CommitView(details, viewModel::showCommitFile)
            sheet.commits.isEmpty() -> EmptyLine(stringResource(R.string.git_no_commits_yet))
            else -> LazyColumn(Modifier.fillMaxWidth().heightIn(max = 480.dp)) {
                items(sheet.commits, key = { it.id }) { commit ->
                    DenseRow(
                        title = commit.message,
                        subtitle = "${commit.shortId} · ${commit.author} · ${relativeTime(commit.timeMillis)}",
                        onClick = { viewModel.showCommit(commit.id) },
                    )
                }
            }
        }
    }
    confirmRevert?.let { commit ->
        NfConfirmDialog(
            title = stringResource(R.string.git_revert_title, commit.commit.shortId),
            message = stringResource(R.string.git_revert_message, commit.commit.message),
            confirmLabel = stringResource(R.string.git_revert),
            onConfirm = { viewModel.revertCommit(commit.commit.id); confirmRevert = null },
            onDismiss = { confirmRevert = null },
        )
    }
}

@Composable
private fun CommitView(details: CommitDetails, onFile: (String) -> Unit) {
    val palette = LocalAppPalette.current
    LazyColumn(Modifier.fillMaxWidth().heightIn(max = 480.dp)) {
        item {
            Column(Modifier.padding(horizontal = 14.dp, vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                SelectionContainer { Text(details.fullMessage, style = MaterialTheme.typography.bodyMedium) }
                Text(
                    "${details.commit.author} <${details.authorEmail}> · ${relativeTime(details.commit.timeMillis)}",
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                SelectionContainer {
                    Text(details.commit.id, style = MaterialTheme.typography.labelSmall.copy(fontFamily = FontFamily.Monospace))
                }
            }
        }
        item { SectionHeader(stringResource(R.string.git_files_changed, details.files.size)) }
        items(details.files, key = { it.path + it.change }) { file ->
            Row(
                Modifier.fillMaxWidth().heightIn(min = 32.dp).clickable { onFile(file.path) }.padding(horizontal = 12.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.weight(1f)) {
                    Text(file.path, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    file.oldPath?.let {
                        Text(stringResource(R.string.git_renamed_from, it), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
                Text(file.change.letter.toString(), style = MaterialTheme.typography.labelMedium, fontWeight = FontWeight.Bold, color = changeColor(file.change, palette))
            }
        }
    }
}

/** Unified diff lines, coloured like a code review; shared by the diff dialog and the history. */
@Composable
internal fun DiffLines(text: String) {
    val palette = LocalAppPalette.current
    val lines = remember(text) { text.lines().filterNot { it.startsWith("diff --git") || it.startsWith("index ") } }
    if (lines.all { it.isBlank() }) {
        Text(stringResource(R.string.git_no_differences), style = MaterialTheme.typography.bodySmall, modifier = Modifier.padding(14.dp))
        return
    }
    LazyColumn(Modifier.fillMaxWidth().heightIn(max = 460.dp).background(MaterialTheme.colorScheme.surfaceContainerLowest)) {
        items(lines) { line ->
            val (background, color) = when {
                line.startsWith("+++") || line.startsWith("---") -> Color.Transparent to MaterialTheme.colorScheme.onSurfaceVariant
                line.startsWith("+") -> palette.success.copy(alpha = 0.14f) to palette.success
                line.startsWith("-") -> palette.error.copy(alpha = 0.14f) to palette.error
                line.startsWith("@@") -> palette.accent.copy(alpha = 0.10f) to palette.accent
                else -> Color.Transparent to MaterialTheme.colorScheme.onSurface
            }
            Text(
                line.ifEmpty { " " },
                style = MaterialTheme.typography.bodySmall.copy(fontFamily = FontFamily.Monospace, fontSize = 11.sp),
                color = color,
                softWrap = false,
                modifier = Modifier.fillMaxWidth().background(background).padding(horizontal = 10.dp, vertical = 1.dp),
            )
        }
    }
}

// ---- Stashes ----

@Composable
private fun StashesDialog(stashes: List<StashInfo>, status: GitStatus?, busy: Boolean, viewModel: WorkspaceViewModel) {
    var message by remember { mutableStateOf("") }
    var pendingDrop by remember { mutableStateOf<StashInfo?>(null) }
    NfDialog(
        title = stringResource(R.string.git_stashes),
        subtitle = stringResource(R.string.git_stashes_subtitle),
        onDismiss = viewModel::closeGitSheet,
    ) {
        Column(Modifier.padding(horizontal = 14.dp, vertical = 10.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            NfTextField(message, { message = it }, placeholder = stringResource(R.string.git_stash_message))
            DialogPrimaryButton(
                stringResource(R.string.git_stash_changes),
                { viewModel.stash(message); message = "" },
                enabled = !busy && status?.hasChanges == true,
            )
        }
        SectionHeader(stringResource(R.string.git_saved_stashes))
        if (stashes.isEmpty()) EmptyLine(stringResource(R.string.git_no_stashes))
        LazyColumn(Modifier.fillMaxWidth().heightIn(max = 360.dp)) {
            items(stashes, key = { it.index }) { stash ->
                var menu by remember { mutableStateOf(false) }
                Box {
                    DenseRow(
                        title = stash.message,
                        subtitle = "stash@{${stash.index}} · ${relativeTime(stash.timeMillis)}",
                        onClick = { if (!busy) menu = true },
                    )
                    DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                        DropdownMenuItem(text = { Text(stringResource(R.string.git_stash_pop)) }, onClick = { menu = false; viewModel.applyStash(stash.index, drop = true) })
                        DropdownMenuItem(text = { Text(stringResource(R.string.git_stash_apply)) }, onClick = { menu = false; viewModel.applyStash(stash.index, drop = false) })
                        DropdownMenuItem(text = { Text(stringResource(R.string.git_stash_drop)) }, onClick = { menu = false; pendingDrop = stash })
                    }
                }
            }
        }
    }
    pendingDrop?.let { stash ->
        NfConfirmDialog(
            title = stringResource(R.string.git_stash_drop_title),
            message = stringResource(R.string.git_stash_drop_message, stash.message),
            confirmLabel = stringResource(R.string.git_stash_drop),
            destructive = true,
            onConfirm = { viewModel.dropStash(stash.index); pendingDrop = null },
            onDismiss = { pendingDrop = null },
        )
    }
}

// ---- Remotes ----

@Composable
private fun RemotesDialog(remotes: List<RemoteInfo>, busy: Boolean, viewModel: WorkspaceViewModel) {
    /** The remote being edited, or a new one (blank name). */
    var editing by remember { mutableStateOf<RemoteInfo?>(null) }
    var pendingRemove by remember { mutableStateOf<RemoteInfo?>(null) }
    NfDialog(
        title = stringResource(R.string.git_remotes),
        subtitle = stringResource(R.string.git_remotes_subtitle),
        onDismiss = viewModel::closeGitSheet,
        actions = {
            DialogSecondaryButton(stringResource(R.string.git_sign_in)) { viewModel.requestGitSignIn() }
            DialogPrimaryButton(stringResource(R.string.git_add_remote), {
                editing = RemoteInfo(if (remotes.none { it.name == "origin" }) "origin" else "", "")
            }, enabled = !busy)
        },
    ) {
        if (remotes.isEmpty()) EmptyLine(stringResource(R.string.git_no_remotes))
        LazyColumn(Modifier.fillMaxWidth().heightIn(max = 400.dp)) {
            items(remotes, key = { it.name }) { remote ->
                var menu by remember { mutableStateOf(false) }
                Box {
                    DenseRow(title = remote.name, subtitle = remote.url, onClick = { if (!busy) menu = true })
                    DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                        DropdownMenuItem(text = { Text(stringResource(R.string.git_fetch)) }, onClick = { menu = false; viewModel.fetch(remote.name) })
                        DropdownMenuItem(text = { Text(stringResource(R.string.git_edit_address)) }, onClick = { menu = false; editing = remote })
                        DropdownMenuItem(text = { Text(stringResource(R.string.action_remove)) }, onClick = { menu = false; pendingRemove = remote })
                    }
                }
            }
        }
    }
    editing?.let { remote ->
        val isNew = remote.url.isEmpty()
        var name by remember(remote) { mutableStateOf(remote.name) }
        var url by remember(remote) { mutableStateOf(remote.url) }
        NfDialog(
            title = if (isNew) stringResource(R.string.git_add_remote) else stringResource(R.string.git_edit_remote, remote.name),
            onDismiss = { editing = null },
            maxWidth = 460.dp,
            actions = {
                DialogSecondaryButton(stringResource(R.string.action_cancel)) { editing = null }
                DialogPrimaryButton(stringResource(R.string.action_save), {
                    viewModel.setRemote(name, url)
                    editing = null
                }, enabled = name.isNotBlank() && url.isNotBlank())
            },
        ) {
            Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (isNew) NfTextField(name, { name = it.trim() }, label = stringResource(R.string.git_remote_name), placeholder = "origin", monospace = true)
                NfTextField(
                    url,
                    { url = it.trim() },
                    label = stringResource(R.string.git_remote_url),
                    placeholder = "https://github.com/user/project.git",
                    supportingText = stringResource(R.string.git_remote_url_hint),
                    monospace = true,
                )
            }
        }
    }
    pendingRemove?.let { remote ->
        NfConfirmDialog(
            title = stringResource(R.string.git_remove_remote_title, remote.name),
            message = stringResource(R.string.git_remove_remote_message),
            confirmLabel = stringResource(R.string.action_remove),
            destructive = true,
            onConfirm = { viewModel.removeRemote(remote.name); pendingRemove = null },
            onDismiss = { pendingRemove = null },
        )
    }
}

// ---- Tags ----

@Composable
private fun TagsDialog(tags: List<TagInfo>, busy: Boolean, viewModel: WorkspaceViewModel) {
    var creating by remember { mutableStateOf(false) }
    var pendingDelete by remember { mutableStateOf<TagInfo?>(null) }
    NfDialog(
        title = stringResource(R.string.git_tags),
        onDismiss = viewModel::closeGitSheet,
        actions = {
            DialogSecondaryButton(stringResource(R.string.git_push_tags)) { viewModel.push(pushTags = true) }
            DialogPrimaryButton(stringResource(R.string.git_new_tag), { creating = true }, enabled = !busy)
        },
    ) {
        if (tags.isEmpty()) EmptyLine(stringResource(R.string.git_no_tags))
        LazyColumn(Modifier.fillMaxWidth().heightIn(max = 400.dp)) {
            items(tags, key = { it.name }) { tag ->
                DenseRow(
                    title = tag.name,
                    subtitle = listOfNotNull(tag.target, tag.message).joinToString(" · "),
                    trailing = {
                        androidx.compose.material3.TextButton(onClick = { pendingDelete = tag }, enabled = !busy) {
                            Text(stringResource(R.string.action_delete), style = MaterialTheme.typography.labelMedium)
                        }
                    },
                )
            }
        }
    }
    if (creating) {
        var name by remember { mutableStateOf("") }
        var message by remember { mutableStateOf("") }
        NfDialog(
            title = stringResource(R.string.git_new_tag),
            subtitle = stringResource(R.string.git_new_tag_subtitle),
            onDismiss = { creating = false },
            maxWidth = 440.dp,
            actions = {
                DialogSecondaryButton(stringResource(R.string.action_cancel)) { creating = false }
                DialogPrimaryButton(stringResource(R.string.action_create), {
                    viewModel.createTag(name, message)
                    creating = false
                }, enabled = name.isNotBlank() && !name.contains(' '))
            },
        ) {
            Column(Modifier.padding(14.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                NfTextField(name, { name = it.trim() }, label = stringResource(R.string.git_tag_name), placeholder = "v1.0.0", monospace = true)
                NfTextField(message, { message = it }, label = stringResource(R.string.git_tag_message), supportingText = stringResource(R.string.git_tag_message_hint))
            }
        }
    }
    pendingDelete?.let { tag ->
        NfConfirmDialog(
            title = stringResource(R.string.git_delete_tag_title, tag.name),
            message = stringResource(R.string.git_delete_tag_message),
            confirmLabel = stringResource(R.string.action_delete),
            destructive = true,
            onConfirm = { viewModel.deleteTag(tag.name); pendingDelete = null },
            onDismiss = { pendingDelete = null },
        )
    }
}

// ---- Sign-in ----

/** User name and access token for the remote's host: kept for this session, or remembered encrypted on request. */
@Composable
private fun GitSignInDialog(request: GitSignInRequest, viewModel: WorkspaceViewModel) {
    var user by remember(request) { mutableStateOf(request.username) }
    var token by remember(request) { mutableStateOf("") }
    var keep by remember(request) { mutableStateOf(request.remembered) }
    NfDialog(
        title = stringResource(R.string.git_sign_in_title),
        subtitle = stringResource(R.string.git_sign_in_host, request.host),
        onDismiss = viewModel::cancelGitSignIn,
        maxWidth = 440.dp,
        actions = {
            if (request.remembered || request.username.isNotEmpty()) DialogSecondaryButton(stringResource(R.string.git_sign_out), viewModel::forgetGitSignIn)
            DialogSecondaryButton(stringResource(R.string.action_cancel), viewModel::cancelGitSignIn)
            DialogPrimaryButton(
                stringResource(R.string.action_continue),
                { viewModel.gitSignIn(user, token, keep) },
                enabled = user.isNotBlank() && token.isNotBlank(),
            )
        },
    ) {
        Column(
            Modifier.padding(14.dp).verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            NfTextField(user, { user = it }, label = stringResource(R.string.clone_user_name))
            NfTextField(
                token,
                { token = it },
                label = stringResource(R.string.clone_access_token),
                supportingText = stringResource(R.string.git_token_hint),
                password = true,
            )
            if (request.canRemember) {
                SwitchRow(
                    stringResource(R.string.git_remember_sign_in),
                    keep,
                    { keep = it },
                    subtitle = stringResource(R.string.git_remember_sign_in_hint),
                )
            }
        }
    }
}

// ---- Shared ----

@Composable
private fun EmptyLine(text: String) {
    Text(
        text,
        style = MaterialTheme.typography.bodySmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = Modifier.fillMaxWidth().padding(horizontal = 14.dp, vertical = 10.dp),
    )
}

private fun relativeTime(millis: Long): String =
    DateUtils.getRelativeTimeSpanString(millis, System.currentTimeMillis(), DateUtils.MINUTE_IN_MILLIS).toString()
