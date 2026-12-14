package io.nativeforge.core.vcs

import org.eclipse.jgit.api.ResetCommand
import org.eclipse.jgit.api.errors.CheckoutConflictException
import org.eclipse.jgit.api.errors.MultipleParentsNotAllowedException
import org.eclipse.jgit.diff.DiffEntry
import org.eclipse.jgit.diff.DiffFormatter
import org.eclipse.jgit.lib.Constants
import org.eclipse.jgit.lib.Repository
import org.eclipse.jgit.lib.RepositoryState
import org.eclipse.jgit.revwalk.RevCommit
import org.eclipse.jgit.revwalk.RevWalk
import org.eclipse.jgit.util.io.DisabledOutputStream
import java.io.ByteArrayOutputStream
import java.io.File

/*
 * History: the log, what a commit changed, reverting a commit, undoing the last one, and
 * getting out of a merge that stopped on conflicts.
 */

/** Commits reachable from HEAD, newest first; [skip] pages through long histories. */
fun GitClient.log(dir: File, max: Int = 50, skip: Int = 0): List<CommitInfo> = withGit(dir, "Could not read the history") { git ->
    if (git.repository.resolve(Constants.HEAD) == null) return@withGit emptyList()
    git.log().setSkip(skip).setMaxCount(max).call().map { it.toInfo() }
}

/** The commit [id] with the files it changed against its first parent (renames detected). */
fun GitClient.commitDetails(dir: File, id: String): CommitDetails = withGit(dir, "Could not read the commit") { git ->
    val repository = git.repository
    RevWalk(repository).use { walk ->
        val commit = walk.parseCommit(resolveCommit(repository, id))
        val files = diffEntries(repository, walk, commit).map { entry ->
            when (entry.changeType) {
                DiffEntry.ChangeType.ADD, DiffEntry.ChangeType.COPY -> CommitFile(entry.newPath, FileChange.ADDED)
                DiffEntry.ChangeType.DELETE -> CommitFile(entry.oldPath, FileChange.DELETED)
                DiffEntry.ChangeType.RENAME -> CommitFile(entry.newPath, FileChange.RENAMED, entry.oldPath)
                else -> CommitFile(entry.newPath, FileChange.MODIFIED)
            }
        }
        CommitDetails(
            commit = commit.toInfo(),
            fullMessage = commit.fullMessage.trim(),
            authorEmail = commit.authorIdent.emailAddress,
            parents = commit.parents.map { it.name },
            files = files,
        )
    }
}

/** Unified diff of [path] in commit [id] against its first parent; a renamed file is found by its old or new path. */
fun GitClient.commitDiff(dir: File, id: String, path: String): String = withGit(dir, "Could not compute the diff") { git ->
    val repository = git.repository
    RevWalk(repository).use { walk ->
        val commit = walk.parseCommit(resolveCommit(repository, id))
        val entry = diffEntries(repository, walk, commit).firstOrNull { it.newPath == path || it.oldPath == path }
            ?: return@withGit ""
        val out = ByteArrayOutputStream()
        DiffFormatter(out).use { formatter ->
            formatter.setRepository(repository)
            formatter.format(entry)
        }
        out.toString(Charsets.UTF_8.name())
    }
}

/**
 * Makes a new commit that undoes commit [id]. Conflicts leave the repository reverting, with
 * markers in the files: resolve and commit, or [abortMerge]. Needs a clean working tree.
 */
fun GitClient.revert(dir: File, id: String, identity: GitIdentity): MergeOutcome = withGit(dir, "Revert failed", identity) { git ->
    val repository = git.repository
    if (repository.repositoryState != RepositoryState.SAFE) throw GitException("Finish or abort the operation in progress first")
    requireNoTrackedChanges(git, "reverting")
    val command = git.revert().include(resolveCommit(repository, id))
    val result = try {
        command.call()
    } catch (e: MultipleParentsNotAllowedException) {
        throw GitException("A merge commit cannot be reverted here")
    } catch (e: CheckoutConflictException) {
        throw localChangesInTheWay(e.conflictingPaths)
    }
    when {
        result != null -> MergeOutcome(MergeStatus.MERGED)
        command.unmergedPaths != null && command.unmergedPaths.isNotEmpty() ->
            MergeOutcome(MergeStatus.CONFLICTS, command.unmergedPaths.sorted())
        else -> command.failingResult?.toOutcome() ?: throw GitException("Revert did not complete")
    }
}

/**
 * Undoes the last commit but keeps its changes, staged, in the files (`git reset --soft HEAD~1`).
 * Returns the undone commit, so its message can be reused. Refuses on the first commit.
 */
fun GitClient.undoLastCommit(dir: File): CommitInfo = withGit(dir, "Could not undo the last commit") { git ->
    val repository = git.repository
    if (repository.repositoryState != RepositoryState.SAFE) throw GitException("Finish or abort the operation in progress first")
    val head = repository.resolve(Constants.HEAD) ?: throw GitException("There is no commit to undo")
    RevWalk(repository).use { walk ->
        val commit = walk.parseCommit(head)
        if (commit.parentCount == 0) throw GitException("This is the first commit; there is nothing before it")
        git.reset().setMode(ResetCommand.ResetType.SOFT).setRef(commit.getParent(0).name).call()
        commit.toInfo()
    }
}

/**
 * Leaves a merge, revert or cherry-pick that stopped on conflicts: the files return to the last
 * commit. Only offered in that state; a merge only starts on a clean tree, so nothing of the
 * user's own is lost (untracked files stay).
 */
fun GitClient.abortMerge(dir: File) = withGit(dir, "Could not abort") { git ->
    val state = git.repository.repositoryState
    if (state == RepositoryState.SAFE) throw GitException("There is no merge in progress")
    if (state.name.startsWith("REBASING")) {
        git.rebase().setOperation(org.eclipse.jgit.api.RebaseCommand.Operation.ABORT).call()
    } else {
        git.reset().setMode(ResetCommand.ResetType.HARD).setRef(Constants.HEAD).call()
    }
    Unit
}

private fun resolveCommit(repository: Repository, id: String) =
    repository.resolve("$id^{commit}") ?: throw GitException("Unknown commit $id")

private fun diffEntries(repository: Repository, walk: RevWalk, commit: RevCommit): List<DiffEntry> =
    DiffFormatter(DisabledOutputStream.INSTANCE).use { formatter ->
        formatter.setRepository(repository)
        formatter.isDetectRenames = true
        val parent = if (commit.parentCount > 0) walk.parseCommit(commit.getParent(0)).tree else null
        formatter.scan(parent, commit.tree)
    }
