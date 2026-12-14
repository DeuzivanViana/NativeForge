package io.nativeforge.core.vcs

/** How a file differs from the last commit. */
enum class FileChange(val letter: Char) {
    ADDED('A'),
    MODIFIED('M'),
    DELETED('D'),
    UNTRACKED('U'),
    CONFLICTING('C'),

    /** Only in a commit's file list: the file moved (see [CommitFile.oldPath]). */
    RENAMED('R'),
}

/** An operation the repository is in the middle of, usually stopped by conflicts. */
enum class RepoState {
    NORMAL,
    MERGING,
    REVERTING,
    CHERRY_PICKING,
    REBASING,

    /** Bisecting, applying patches and other states NativeForge does not start itself. */
    OTHER,
}

/** Working tree state of a repository. Paths are relative to the repository root, with '/' separators. */
data class GitStatus(
    /** Current branch, or a short commit id when HEAD is detached; null before the first commit. */
    val branch: String?,
    /** Every changed path, as the explorer shows it (a file staged and changed again counts once). */
    val changes: Map<String, FileChange>,
    /** True when the repository has no commit yet. */
    val isEmpty: Boolean = false,
    /** Changes in the index: what the next commit takes. */
    val staged: Map<String, FileChange> = emptyMap(),
    /** Changes not staged yet, untracked files and conflicts. */
    val unstaged: Map<String, FileChange> = changes,
    val state: RepoState = RepoState.NORMAL,
    /** Remote branch the current branch follows ("origin/main"), or null. */
    val upstream: String? = null,
    /** Commits on the branch that its upstream does not have. */
    val ahead: Int = 0,
    /** Commits on the upstream that the branch does not have (as of the last fetch). */
    val behind: Int = 0,
) {
    val hasChanges: Boolean get() = changes.isNotEmpty()
    val conflicts: Set<String> get() = changes.filterValues { it == FileChange.CONFLICTING }.keys
}

data class CommitInfo(
    val id: String,
    val shortId: String,
    val message: String,
    val author: String,
    val timeMillis: Long,
)

/** A commit with its full message and the files it changed against its first parent. */
data class CommitDetails(
    val commit: CommitInfo,
    val fullMessage: String,
    val authorEmail: String,
    val parents: List<String>,
    val files: List<CommitFile>,
)

/** A file a commit changed; [oldPath] is set for a rename. */
data class CommitFile(val path: String, val change: FileChange, val oldPath: String? = null)

/** A local branch ("main") or a remote-tracking one ("origin/main"). */
data class BranchInfo(
    val name: String,
    val isRemote: Boolean,
    val isCurrent: Boolean,
    /** Remote branch a local branch follows ("origin/main"). */
    val upstream: String? = null,
    val ahead: Int = 0,
    val behind: Int = 0,
    val lastCommit: CommitInfo? = null,
    /** True when the current branch already contains every commit of this one (safe to delete). */
    val isMerged: Boolean = true,
)

enum class MergeStatus { UP_TO_DATE, FAST_FORWARD, MERGED, CONFLICTS }

/** Result of a merge, pull, revert or stash apply. [conflicts] lists files left with conflict markers. */
data class MergeOutcome(val status: MergeStatus, val conflicts: List<String> = emptyList())

data class RemoteInfo(val name: String, val url: String)

/** A stash entry; [index] is n in `stash@{n}`, 0 being the newest. */
data class StashInfo(val index: Int, val message: String, val timeMillis: Long)

/** A tag; [message] is null for a lightweight tag. */
data class TagInfo(val name: String, val target: String, val message: String?)

/** Name and e-mail written into commits. */
data class GitIdentity(val name: String, val email: String)

/**
 * HTTPS credentials. For GitHub, GitLab and most hosts the password is a personal
 * access token. They are used for one operation and never written to disk.
 */
data class GitCredentials(val username: String, val password: String)

/** Progress of a clone, pull or push. [percent] is null while the total is unknown. */
data class GitProgress(val task: String, val percent: Int?)

open class GitException(message: String, cause: Throwable? = null) : Exception(message, cause)

/** The server refused the operation without (valid) credentials: ask for a user name and token and retry. */
class GitAuthException(message: String, cause: Throwable? = null) : GitException(message, cause)
