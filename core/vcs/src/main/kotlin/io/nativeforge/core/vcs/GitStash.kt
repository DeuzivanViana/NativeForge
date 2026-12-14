package io.nativeforge.core.vcs

import org.eclipse.jgit.api.errors.StashApplyFailureException
import org.eclipse.jgit.diff.DiffFormatter
import org.eclipse.jgit.lib.PersonIdent
import org.eclipse.jgit.lib.Repository
import org.eclipse.jgit.revwalk.RevCommit
import org.eclipse.jgit.revwalk.RevWalk
import org.eclipse.jgit.util.io.DisabledOutputStream
import java.io.File

/*
 * Stash: put uncommitted work aside (new files included) and bring it back later.
 */

/** Saves every uncommitted change, untracked files included, and cleans the tree. False when there was nothing to save. */
fun GitClient.stash(dir: File, message: String, identity: GitIdentity): Boolean = withGit(dir, "Could not stash the changes", identity) { git ->
    val branch = git.repository.branch ?: throw GitException("Make a first commit before stashing")
    if (git.repository.resolve("HEAD") == null) throw GitException("Make a first commit before stashing")
    val command = git.stashCreate()
        .setIncludeUntracked(true)
        .setPerson(PersonIdent(identity.name, identity.email))
    if (message.isNotBlank()) command.setWorkingDirectoryMessage("On $branch: ${message.trim()}")
    command.call() != null
}

fun GitClient.stashes(dir: File): List<StashInfo> = withGit(dir, "Could not list the stashes") { git ->
    if (git.repository.resolve("HEAD") == null) return@withGit emptyList()
    git.stashList().call().mapIndexed { i, commit -> StashInfo(i, commit.shortMessage, commit.commitTime * 1000L) }
}

/** Applies `stash@{index}` to the working tree, and drops it afterwards when [drop] (pop). Fails, changing nothing, when local changes collide. */
fun GitClient.applyStash(dir: File, index: Int, drop: Boolean) = withGit(dir, "Could not apply the stash") { git ->
    requireStash(git.stashList().call().size, index)
    val status = git.status().call()
    // JGit applies on top of a dirty tree; refuse when a stashed file has local changes, so
    // nothing of the user's is merged over.
    val stashed = stashedPaths(git.repository, index)
    val clashing = status.uncommittedChanges.intersect(stashed) + status.untracked.intersect(stashed)
    if (clashing.isNotEmpty()) throw localChangesInTheWay(clashing)
    try {
        git.stashApply().setStashRef("stash@{$index}").setRestoreUntracked(true).call()
    } catch (e: StashApplyFailureException) {
        throw GitException("The stash conflicts with the files; commit or discard your changes first", e)
    }
    if (drop) git.stashDrop().setStashRef(index).call()
    Unit
}

fun GitClient.dropStash(dir: File, index: Int) = withGit(dir, "Could not drop the stash") { git ->
    requireStash(git.stashList().call().size, index)
    git.stashDrop().setStashRef(index).call()
    Unit
}

private fun requireStash(count: Int, index: Int) {
    if (index !in 0 until count) throw GitException("There is no stash $index")
}

/** Paths a stash changes: its working-tree commit against HEAD at stash time, plus its untracked files. */
private fun stashedPaths(repository: Repository, index: Int): Set<String> =
    RevWalk(repository).use { walk ->
        val stash = walk.parseCommit(repository.resolve("stash@{$index}"))
        val paths = HashSet<String>()
        fun collect(from: RevCommit?, to: RevCommit) {
            DiffFormatter(DisabledOutputStream.INSTANCE).use { formatter ->
                formatter.setRepository(repository)
                formatter.scan(from?.let { walk.parseCommit(it).tree }, walk.parseCommit(to).tree).forEach {
                    if (it.oldPath != "/dev/null") paths += it.oldPath
                    if (it.newPath != "/dev/null") paths += it.newPath
                }
            }
        }
        collect(stash.getParent(0), stash)
        if (stash.parentCount > 2) collect(null, stash.getParent(2))
        paths
    }
