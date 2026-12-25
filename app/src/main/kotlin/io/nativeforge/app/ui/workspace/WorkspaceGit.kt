package io.nativeforge.app.ui.workspace

import androidx.annotation.StringRes
import io.nativeforge.app.R
import io.nativeforge.app.git.GitCredentialStore
import io.nativeforge.core.common.coroutines.withSlowNotice
import io.nativeforge.core.vcs.GitAuthException
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.core.vcs.GitCredentials
import io.nativeforge.core.vcs.GitIdentity
import io.nativeforge.core.vcs.MergeOutcome
import io.nativeforge.core.vcs.MergeStatus
import io.nativeforge.core.vcs.abortMerge
import io.nativeforge.core.vcs.applyStash
import io.nativeforge.core.vcs.branches
import io.nativeforge.core.vcs.checkout
import io.nativeforge.core.vcs.commit
import io.nativeforge.core.vcs.commitDetails
import io.nativeforge.core.vcs.commitDiff
import io.nativeforge.core.vcs.createBranch
import io.nativeforge.core.vcs.createTag
import io.nativeforge.core.vcs.deleteBranch
import io.nativeforge.core.vcs.deleteTag
import io.nativeforge.core.vcs.dropStash
import io.nativeforge.core.vcs.fetch
import io.nativeforge.core.vcs.ignore
import io.nativeforge.core.vcs.log
import io.nativeforge.core.vcs.merge
import io.nativeforge.core.vcs.remotes
import io.nativeforge.core.vcs.remoteHost
import io.nativeforge.core.vcs.removeRemote
import io.nativeforge.core.vcs.renameBranch
import io.nativeforge.core.vcs.revert
import io.nativeforge.core.vcs.setRemote
import io.nativeforge.core.vcs.stage
import io.nativeforge.core.vcs.stash
import io.nativeforge.core.vcs.stashes
import io.nativeforge.core.vcs.tags
import io.nativeforge.core.vcs.undoLastCommit
import io.nativeforge.core.vcs.unstage
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/**
 * The Changes tab and its dialogs: status with staging, commit, pull/push/fetch, branches,
 * history, stashes, remotes, tags and sign-in. One operation runs at a time
 * ([WorkspaceUiState.gitBusy]); open files are saved before and re-read after operations that
 * change them, and an open dialog is re-read after each operation.
 *
 * @param git read lazily: the client sets JGit up the first time it is used.
 * @param identity author of new commits, from Settings.
 * @param credentials user names and tokens by host, shared by every project.
 */
internal class WorkspaceGit(
    private val host: WorkspaceHost,
    private val git: () -> GitClient,
    private val identity: () -> GitIdentity,
    private val credentials: GitCredentialStore = GitCredentialStore(prefs = null, cipher = null),
) {
    private val state get() = host.state
    private val strings get() = host.strings

    /** Reads the repository status in the background; cheap enough to run after each save. */
    fun refresh() {
        val project = host.project ?: return
        host.scope.launch {
            val status = withContext(host.background) {
                val client = git()
                if (client.isRepository(project.root)) runCatching { client.status(project.root) }.getOrNull() else null
            }
            state.update { it.copy(git = status) }
        }
    }

    // ---- Changes: init, staging, commit, discard ----

    fun init() = task(strings.get(R.string.git_creating_repository)) { root ->
        git().init(root)
        strings.get(R.string.git_repository_created)
    }

    fun stage(paths: List<String>) = task(strings.get(R.string.git_staging), quiet = true) { root ->
        git().stage(root, paths)
        ""
    }

    fun unstage(paths: List<String>) = task(strings.get(R.string.git_staging), quiet = true) { root ->
        git().unstage(root, paths)
        ""
    }

    /** Commits the staged changes, or every change when nothing is staged; [amend] replaces the last commit. */
    fun commit(message: String, amend: Boolean = false) = task(strings.get(R.string.git_committing)) { root ->
        val commit = git().commit(root, message, identity(), amend)
        strings.get(if (amend) R.string.git_amended else R.string.git_committed, commit.shortId)
    }

    fun undoLastCommit() = task(strings.get(R.string.git_undoing)) { root ->
        val undone = git().undoLastCommit(root)
        state.update { it.copy(gitCommitDraft = undone.message) }
        strings.get(R.string.git_undone, undone.shortId)
    }

    fun commitDraftShown() = state.update { it.copy(gitCommitDraft = null) }

    fun showDiff(relativePath: String) {
        val project = host.project ?: return
        host.scope.launch {
            host.saveAll()
            val text = withContext(host.io) {
                runCatching { git().diff(project.root, relativePath) }.getOrElse { it.message.orEmpty() }
            }
            state.update { it.copy(diff = DiffView(relativePath, it.git?.changes?.get(relativePath), text)) }
        }
    }

    fun closeDiff() = state.update { it.copy(diff = null) }

    fun discard(relativePath: String) = task(
        strings.get(R.string.git_discarding),
        afterSuccess = {
            state.update { it.copy(diff = null) }
            host.reloadOpenDocuments()
        },
    ) { root ->
        git().discard(root, relativePath)
        strings.get(R.string.git_discarded, relativePath)
    }

    fun abortMerge() = task(strings.get(R.string.git_aborting), afterSuccess = host::reloadOpenDocuments) { root ->
        git().abortMerge(root)
        strings.get(R.string.git_aborted)
    }

    /** Adds a file or folder of the explorer to the project's .gitignore. */
    fun ignore(relativePath: String, isDirectory: Boolean) = task(strings.get(R.string.git_updating_gitignore)) { root ->
        val pattern = "/" + relativePath.trim('/') + if (isDirectory) "/" else ""
        if (git().ignore(root, pattern)) strings.get(R.string.git_ignored, pattern) else strings.get(R.string.git_already_ignored, pattern)
    }

    // ---- Network: pull, push, fetch, sign-in ----

    fun pull(): Unit = network(strings.get(R.string.git_pulling), host::reloadOpenDocuments, ::pull) { root, creds ->
        outcomeText(R.string.git_pull_result, git().pull(root, creds, identity()))
    }

    fun push(pushTags: Boolean = false): Unit = network(strings.get(R.string.git_pushing), null, { push(pushTags) }) { root, creds ->
        strings.get(R.string.git_push_result, git().push(root, creds, pushTags))
    }

    fun fetch(remote: String? = null): Unit = network(strings.get(R.string.git_fetching), null, { fetch(remote) }, remote) { root, creds ->
        strings.get(R.string.git_fetch_result, git().fetch(root, remote, creds))
    }

    /** Opens the sign-in dialog for the current remote's host (the "Sign in" menu entry). */
    fun requestSignIn() {
        val project = host.project ?: return
        host.scope.launch {
            val hostName = withContext(host.io) { runCatching { git().remoteHost(project.root) }.getOrNull() }
            if (hostName == null) host.showMessage(strings.get(R.string.git_no_remote)) else askSignIn(hostName, retry = null)
        }
    }

    fun signIn(username: String, token: String, remember: Boolean) {
        val request = state.value.gitSignIn ?: return
        credentials.put(request.host, GitCredentials(username.trim(), token.trim()), remember)
        state.update { it.copy(gitSignIn = null) }
        request.retry?.invoke()
    }

    fun forgetSignIn() {
        val request = state.value.gitSignIn ?: return
        credentials.forget(request.host)
        state.update { it.copy(gitSignIn = null) }
        host.showMessage(strings.get(R.string.git_signed_out, request.host))
    }

    fun cancelSignIn() = state.update { it.copy(gitSignIn = null) }

    private fun askSignIn(hostName: String, retry: (() -> Unit)?) {
        val saved = credentials.get(hostName)
        state.update {
            it.copy(
                gitSignIn = GitSignInRequest(
                    host = hostName,
                    username = saved?.username.orEmpty(),
                    remembered = credentials.isRemembered(hostName),
                    canRemember = credentials.canRemember,
                    retry = retry,
                ),
            )
        }
    }

    /**
     * A [task] that talks to the current remote with the credentials saved for its host. When
     * the server asks for a sign-in, the sign-in dialog opens and [again] runs after it.
     */
    private fun network(
        label: String,
        afterSuccess: (() -> Unit)?,
        again: () -> Unit,
        remote: String? = null,
        block: (File, GitCredentials?) -> String,
    ) {
        var signInHost: String? = null
        task(
            label,
            afterSuccess = afterSuccess,
            onAuthFailure = { signInHost?.let { askSignIn(it, again) } != null },
        ) { root ->
            // The host requests really go to (insteadOf applied); the client hands the sign-in to it only.
            signInHost = git().remoteHost(root, remote)
            block(root, signInHost?.let(credentials::get))
        }
    }

    // ---- Branches ----

    fun openBranches() = openSheet(read = ::readBranches)

    private fun readBranches(client: GitClient, root: File): GitSheet = GitSheet.Branches(client.branches(root))

    fun checkout(name: String) = task(strings.get(R.string.git_switching), afterSuccess = host::reloadOpenDocuments) { root ->
        git().checkout(root, name)
        strings.get(R.string.git_switched, name.substringAfter('/').takeIf { '/' in name } ?: name)
    }

    fun createBranch(name: String, startPoint: String?, checkout: Boolean) =
        task(strings.get(R.string.git_creating_branch), afterSuccess = host::reloadOpenDocuments.takeIf { checkout }) { root ->
            git().createBranch(root, name.trim(), startPoint, checkout)
            strings.get(R.string.git_branch_created, name.trim())
        }

    fun renameBranch(from: String, to: String) = task(strings.get(R.string.git_renaming_branch)) { root ->
        git().renameBranch(root, from, to.trim())
        strings.get(R.string.git_branch_renamed, to.trim())
    }

    fun deleteBranch(name: String, force: Boolean) = task(strings.get(R.string.git_deleting_branch)) { root ->
        git().deleteBranch(root, name, force)
        strings.get(R.string.git_branch_deleted, name)
    }

    fun merge(name: String) = task(strings.get(R.string.git_merging), afterSuccess = host::reloadOpenDocuments) { root ->
        outcomeText(R.string.git_merge_result, git().merge(root, name, identity()))
    }

    // ---- History ----

    fun openHistory() = openSheet(read = ::readHistory)

    private fun readHistory(client: GitClient, root: File): GitSheet {
        val commits = client.log(root, max = HISTORY_PAGE + 1)
        return GitSheet.History(commits.take(HISTORY_PAGE), hasMore = commits.size > HISTORY_PAGE)
    }

    fun loadMoreHistory() = updateSheet<GitSheet.History> { client, root, sheet ->
        val more = client.log(root, max = HISTORY_PAGE + 1, skip = sheet.commits.size)
        sheet.copy(commits = sheet.commits + more.take(HISTORY_PAGE), hasMore = more.size > HISTORY_PAGE)
    }

    fun showCommit(id: String) = updateSheet<GitSheet.History> { client, root, sheet ->
        sheet.copy(details = client.commitDetails(root, id), diff = null)
    }

    fun showCommitFile(path: String) = updateSheet<GitSheet.History> { client, root, sheet ->
        val details = sheet.details ?: return@updateSheet sheet
        val change = details.files.firstOrNull { it.path == path }?.change
        sheet.copy(diff = DiffView(path, change, client.commitDiff(root, details.commit.id, path)))
    }

    /** Back from a file's diff to its commit, or from a commit to the list. */
    fun historyBack() = state.update { s ->
        val sheet = s.gitSheet as? GitSheet.History ?: return@update s
        s.copy(gitSheet = if (sheet.diff != null) sheet.copy(diff = null) else sheet.copy(details = null))
    }

    fun revert(id: String) = task(strings.get(R.string.git_reverting), afterSuccess = host::reloadOpenDocuments) { root ->
        outcomeText(R.string.git_revert_result, git().revert(root, id, identity()))
    }

    // ---- Stashes ----

    fun openStashes() = openSheet { client, root -> GitSheet.Stashes(client.stashes(root)) }

    fun stash(message: String) = task(strings.get(R.string.git_stashing), afterSuccess = host::reloadOpenDocuments) { root ->
        if (git().stash(root, message, identity())) strings.get(R.string.git_stashed) else strings.get(R.string.git_nothing_to_stash)
    }

    fun applyStash(index: Int, drop: Boolean) = task(strings.get(R.string.git_applying_stash), afterSuccess = host::reloadOpenDocuments) { root ->
        git().applyStash(root, index, drop)
        strings.get(if (drop) R.string.git_stash_popped else R.string.git_stash_applied)
    }

    fun dropStash(index: Int) = task(strings.get(R.string.git_dropping_stash)) { root ->
        git().dropStash(root, index)
        strings.get(R.string.git_stash_dropped)
    }

    // ---- Remotes ----

    fun openRemotes() = openSheet { client, root -> GitSheet.Remotes(client.remotes(root)) }

    fun setRemote(name: String, url: String) = task(strings.get(R.string.git_saving_remote)) { root ->
        git().setRemote(root, name.trim(), url)
        strings.get(R.string.git_remote_saved, name.trim())
    }

    fun removeRemote(name: String) = task(strings.get(R.string.git_removing_remote)) { root ->
        git().removeRemote(root, name)
        strings.get(R.string.git_remote_removed, name)
    }

    // ---- Tags ----

    fun openTags() = openSheet { client, root -> GitSheet.Tags(client.tags(root)) }

    fun createTag(name: String, message: String) = task(strings.get(R.string.git_creating_tag)) { root ->
        git().createTag(root, name.trim(), message, identity())
        strings.get(R.string.git_tag_created, name.trim())
    }

    fun deleteTag(name: String) = task(strings.get(R.string.git_deleting_tag)) { root ->
        git().deleteTag(root, name)
        strings.get(R.string.git_tag_deleted, name)
    }

    fun closeSheet() = state.update { it.copy(gitSheet = null) }

    // ---- Plumbing ----

    private fun outcomeText(@StringRes prefix: Int, outcome: MergeOutcome): String = strings.get(
        prefix,
        when (outcome.status) {
            MergeStatus.UP_TO_DATE -> strings.get(R.string.git_outcome_up_to_date)
            MergeStatus.FAST_FORWARD -> strings.get(R.string.git_outcome_fast_forward)
            MergeStatus.MERGED -> strings.get(R.string.git_outcome_merged)
            MergeStatus.CONFLICTS -> strings.get(R.string.git_outcome_conflicts, outcome.conflicts.joinToString())
        },
    )

    /**
     * Reads a dialog's content in the background and shows it. With [onlyIfOpen] (a reload) the
     * result is dropped when the user closed the dialog meanwhile.
     */
    private fun openSheet(onlyIfOpen: Boolean = false, read: (GitClient, File) -> GitSheet) {
        val project = host.project ?: return
        host.scope.launch {
            val label = strings.get(R.string.progress_reading_repository)
            // Shown where the operations are (the Changes tab), and only when none of them runs.
            val result = withSlowNotice(
                show = { state.update { if (it.gitBusy == null) it.copy(gitBusy = label) else it } },
                hide = { state.update { if (it.gitBusy == label) it.copy(gitBusy = null) else it } },
            ) { withContext(host.io) { runCatching { read(git(), project.root) } } }
            result.onSuccess { sheet ->
                state.update { if (onlyIfOpen && it.gitSheet == null) it else it.copy(gitSheet = sheet) }
            }.onFailure { host.showMessage(it.message ?: it.javaClass.simpleName) }
        }
    }

    /** Changes the open dialog of type [T] with what [read] returns for it; nothing when another or none is open. */
    private inline fun <reified T : GitSheet> updateSheet(crossinline read: (GitClient, File, T) -> GitSheet) {
        val current = state.value.gitSheet as? T ?: return
        openSheet(onlyIfOpen = true) { client, root -> read(client, root, current) }
    }

    /** Re-reads the open dialog after an operation (a new branch, a dropped stash…). */
    private fun reloadSheet() {
        val read: ((GitClient, File) -> GitSheet)? = when (state.value.gitSheet) {
            is GitSheet.Branches -> ::readBranches
            is GitSheet.History -> ::readHistory
            is GitSheet.Stashes -> { client, root -> GitSheet.Stashes(client.stashes(root)) }
            is GitSheet.Remotes -> { client, root -> GitSheet.Remotes(client.remotes(root)) }
            is GitSheet.Tags -> { client, root -> GitSheet.Tags(client.tags(root)) }
            null -> null
        }
        read?.let { openSheet(onlyIfOpen = true, read = it) }
    }

    /**
     * Saves every open file, runs [block] on the I/O dispatcher with the project root and shows
     * the message it returns (or the error; nothing on success when [quiet]). [afterSuccess] runs
     * on the main thread, only when [block] did not fail. [onAuthFailure] may take over a
     * sign-in error (returns true when it did) instead of showing it.
     */
    private fun task(
        label: String,
        afterSuccess: (() -> Unit)? = null,
        quiet: Boolean = false,
        onAuthFailure: (() -> Boolean)? = null,
        block: (File) -> String,
    ) {
        val project = host.project ?: return
        if (state.value.gitBusy != null) return
        // Busy before the first suspension (saving), so a second tap cannot start a second
        // operation, and idle again whatever happens, so the panel never stays locked.
        state.update { it.copy(gitBusy = label) }
        host.scope.launch {
            try {
                host.saveAll()
                val result = withContext(host.io) {
                    try {
                        Result.success(block(project.root))
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        // JGit also throws unchecked and I/O errors (a full disk, a locked index).
                        Result.failure(e)
                    }
                }
                val error = result.exceptionOrNull()
                when {
                    error == null -> {
                        afterSuccess?.invoke()
                        if (!quiet) host.showMessage(result.getOrThrow())
                    }
                    error is GitAuthException && onAuthFailure?.invoke() == true -> Unit
                    else -> host.showMessage(error.message ?: error.javaClass.simpleName)
                }
            } finally {
                state.update { it.copy(gitBusy = null) }
                host.refreshFiles()
                reloadSheet()
            }
        }
    }

    companion object {
        /** Author used when Settings has no name or e-mail. */
        fun identityOf(name: String, email: String) = GitIdentity(
            name.ifBlank { "NativeForge user" },
            email.ifBlank { "user@nativeforge.invalid" },
        )

        private const val HISTORY_PAGE = 50
    }
}
