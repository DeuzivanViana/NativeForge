package io.nativeforge.core.remote

import io.nativeforge.core.project.model.Project
import io.nativeforge.core.vcs.CommitInfo
import io.nativeforge.core.vcs.GitAuthException
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.core.vcs.GitCredentials
import io.nativeforge.core.vcs.GitException
import io.nativeforge.core.vcs.GitIdentity
import io.nativeforge.core.vcs.MergeOutcome
import io.nativeforge.core.vcs.MergeStatus
import io.nativeforge.core.vcs.abortMerge
import io.nativeforge.core.vcs.branches
import io.nativeforge.core.vcs.checkout
import io.nativeforge.core.vcs.commit
import io.nativeforge.core.vcs.commitDetails
import io.nativeforge.core.vcs.commitDiff
import io.nativeforge.core.vcs.createBranch
import io.nativeforge.core.vcs.fetch
import io.nativeforge.core.vcs.log
import io.nativeforge.core.vcs.remoteHost
import io.nativeforge.core.vcs.stage
import io.nativeforge.core.vcs.undoLastCommit
import io.nativeforge.core.vcs.unstage
import kotlinx.serialization.json.JsonObject
import java.io.File
import java.util.concurrent.TimeUnit
import java.util.concurrent.locks.ReentrantLock

/**
 * The app's git for the browser. [credentials] are the ones saved on the phone, by host: they
 * are used there and never sent to a browser, nor can a browser set them.
 */
class RemoteGit(
    val client: () -> GitClient,
    val identity: () -> GitIdentity,
    val credentials: (String) -> GitCredentials?,
)

/** Reads and operations of the source control panel, one operation at a time. */
internal class GitApi(private val git: RemoteGit) {
    private val busy = ReentrantLock()

    fun status(project: Project): JsonObject {
        val client = git.client()
        if (!client.isRepository(project.root)) return Json.obj("repository" to false)
        val status = reading { client.status(project.root) }
        fun changes(map: Map<String, io.nativeforge.core.vcs.FileChange>) =
            map.entries.sortedBy { it.key.lowercase() }.take(MAX_CHANGES).map { (path, change) -> mapOf("path" to path, "change" to change.letter.toString()) }
        return Json.obj(
            "repository" to true,
            "branch" to status.branch,
            "empty" to status.isEmpty,
            "state" to status.state.name,
            "upstream" to status.upstream,
            "ahead" to status.ahead,
            "behind" to status.behind,
            "staged" to changes(status.staged),
            "unstaged" to changes(status.unstaged),
            "total" to status.changes.size,
        )
    }

    /** The diff of `path` against the last commit, or what the commit `commit` did to it. */
    fun diff(project: Project, path: String, commit: String?): JsonObject {
        val text = reading {
            if (commit != null) git.client().commitDiff(project.root, commit, path) else git.client().diff(project.root, path)
        }
        return Json.obj("text" to text.take(MAX_DIFF), "truncated" to (text.length > MAX_DIFF))
    }

    fun log(project: Project, skip: Int): JsonObject {
        val commits = reading { git.client().log(project.root, max = PAGE + 1, skip = skip.coerceAtLeast(0)) }
        return Json.obj("commits" to commits.take(PAGE).map(::commitJson), "more" to (commits.size > PAGE))
    }

    fun commit(project: Project, id: String): JsonObject {
        val details = reading { git.client().commitDetails(project.root, id) }
        return Json.obj(
            "commit" to commitJson(details.commit),
            "message" to details.fullMessage,
            "files" to details.files.take(MAX_CHANGES).map { mapOf("path" to it.path, "change" to it.change.letter.toString(), "from" to it.oldPath) },
        )
    }

    fun branches(project: Project): JsonObject = Json.obj(
        "branches" to reading { git.client().branches(project.root) }.map {
            mapOf("name" to it.name, "remote" to it.isRemote, "current" to it.isCurrent, "ahead" to it.ahead, "behind" to it.behind, "last" to it.lastCommit?.let(::commitJson))
        },
    )

    /** Runs the operation `op`; returns the sentence to show ("" for the quiet ones). */
    fun run(project: Project, body: JsonObject): String {
        check(busy.tryLock(500, TimeUnit.MILLISECONDS)) { "Another git operation is running" }
        try {
            return operation(git.client(), project.root, body)
        } catch (e: GitAuthException) {
            // 403, not 401: the browser is signed in here, the phone is not signed in there.
            throw FileAccessException(403, "The git server asks for a sign-in. On the phone, open this project's Changes tab and use Sign in, then try again.")
        } catch (e: GitException) {
            throw FileAccessException(409, e.message ?: "Git failed")
        } finally {
            busy.unlock()
        }
    }

    private fun operation(client: GitClient, root: File, body: JsonObject): String {
        val paths = body.strings("paths")
        fun saved() = client.remoteHost(root)?.let(git.credentials)
        return when (body.string("op")) {
            "init" -> { client.init(root); "Repository created" }
            "stage" -> { client.stage(root, paths); "" }
            "unstage" -> { client.unstage(root, paths); "" }
            "discard" -> { paths.forEach { client.discard(root, it) }; "Changes discarded" }
            "commit" -> {
                val message = body.string("message")?.trim().orEmpty()
                require(message.isNotEmpty()) { "Write a commit message" }
                "Committed ${client.commit(root, message, git.identity(), body.bool("amend") == true).shortId}"
            }
            "undo" -> "Undid the commit ${client.undoLastCommit(root).shortId}; its changes are kept"
            "abort" -> { client.abortMerge(root); "Merge aborted" }
            "fetch" -> "Fetched: ${client.fetch(root, null, saved())}"
            "pull" -> "Pull: ${outcome(client.pull(root, saved(), git.identity()))}"
            "push" -> "Pushed: ${client.push(root, saved())}"
            "checkout" -> { client.checkout(root, name(body)); "Switched to ${name(body)}" }
            "branch" -> { client.createBranch(root, name(body)); "Created the branch ${name(body)}" }
            else -> throw IllegalArgumentException("Unknown operation")
        }
    }

    private fun name(body: JsonObject): String =
        body.string("name")?.trim()?.takeIf { it.isNotEmpty() } ?: throw IllegalArgumentException("Missing branch name")

    private fun outcome(outcome: MergeOutcome): String = when (outcome.status) {
        MergeStatus.UP_TO_DATE -> "already up to date"
        MergeStatus.FAST_FORWARD -> "updated"
        MergeStatus.MERGED -> "merged"
        MergeStatus.CONFLICTS -> "conflicts in ${outcome.conflicts.joinToString()}"
    }

    private fun commitJson(commit: CommitInfo) =
        mapOf("id" to commit.id, "short" to commit.shortId, "message" to commit.message, "author" to commit.author, "time" to commit.timeMillis)

    private fun <T> reading(block: () -> T): T = try {
        block()
    } catch (e: GitException) {
        throw FileAccessException(409, e.message ?: "Git failed")
    }

    companion object {
        private const val PAGE = 50
        private const val MAX_CHANGES = 2_000
        private const val MAX_DIFF = 512 * 1024

        /** The branch a project is on, read from `.git/HEAD` alone (the project list shows it for every project). */
        fun branchOf(root: File): String? = runCatching {
            val head = File(root, ".git/HEAD").takeIf { it.isFile && it.length() < 1024 } ?: return null
            head.readText().trim().let { if (it.startsWith("ref: refs/heads/")) it.removePrefix("ref: refs/heads/") else it.take(7) }
        }.getOrNull()
    }
}
