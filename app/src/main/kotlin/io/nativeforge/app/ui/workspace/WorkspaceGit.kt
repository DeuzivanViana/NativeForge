package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.core.vcs.GitCredentials
import io.nativeforge.core.vcs.GitIdentity
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/**
 * The Changes panel: repository status, commit, pull, push, diff and discard. One operation
 * runs at a time ([WorkspaceUiState.gitBusy]); open files are saved before and re-read after
 * operations that change them.
 *
 * @param git read lazily: the client sets JGit up the first time it is used.
 * @param identity author of new commits, from Settings.
 */
internal class WorkspaceGit(
    private val host: WorkspaceHost,
    private val git: () -> GitClient,
    private val identity: () -> GitIdentity,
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

    fun init() = task(strings.get(R.string.git_creating_repository)) { root ->
        git().init(root)
        strings.get(R.string.git_repository_created)
    }

    fun commit(message: String) = task(strings.get(R.string.git_committing)) { root ->
        val commit = git().commitAll(root, message, identity())
        strings.get(R.string.git_committed, commit.shortId)
    }

    fun pull(credentials: GitCredentials?) = task(strings.get(R.string.git_pulling), afterSuccess = host::reloadOpenDocuments) { root ->
        strings.get(R.string.git_pull_result, git().pull(root, credentials))
    }

    fun push(credentials: GitCredentials?) = task(strings.get(R.string.git_pushing)) { root ->
        strings.get(R.string.git_push_result, git().push(root, credentials))
    }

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

    /**
     * Saves every open file, runs [block] on the I/O dispatcher with the project root and shows
     * the message it returns (or the error). [afterSuccess] runs on the main thread, only when
     * [block] did not fail.
     */
    private fun task(label: String, afterSuccess: (() -> Unit)? = null, block: (File) -> String) {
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
                if (result.isSuccess) afterSuccess?.invoke()
                host.showMessage(result.getOrElse { it.message ?: it.javaClass.simpleName })
            } finally {
                state.update { it.copy(gitBusy = null) }
                host.refreshFiles()
            }
        }
    }

    companion object {
        /** Author used when Settings has no name or e-mail. */
        fun identityOf(name: String, email: String) = GitIdentity(
            name.ifBlank { "NativeForge user" },
            email.ifBlank { "user@nativeforge.invalid" },
        )
    }
}
