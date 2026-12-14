package io.nativeforge.core.vcs

import org.eclipse.jgit.api.CreateBranchCommand
import org.eclipse.jgit.api.ListBranchCommand
import org.eclipse.jgit.api.errors.CannotDeleteCurrentBranchException
import org.eclipse.jgit.api.errors.CheckoutConflictException
import org.eclipse.jgit.api.errors.NotMergedException
import org.eclipse.jgit.api.errors.RefAlreadyExistsException
import org.eclipse.jgit.lib.BranchTrackingStatus
import org.eclipse.jgit.lib.Constants
import org.eclipse.jgit.lib.Ref
import org.eclipse.jgit.lib.Repository
import org.eclipse.jgit.revwalk.RevWalk
import java.io.File

/*
 * Branches: list, create, switch, rename, delete and merge. Remote branches ("origin/main")
 * are listed after the local ones and become local tracking branches when checked out.
 */

/** Local branches, then remote-tracking ones, each sorted by name. */
fun GitClient.branches(dir: File): List<BranchInfo> = withGit(dir, "Could not list the branches") { git ->
    val repository = git.repository
    val current = repository.fullBranch
    val head = repository.resolve(Constants.HEAD)
    RevWalk(repository).use { walk ->
        val headCommit = head?.let { walk.parseCommit(it) }
        fun info(ref: Ref, remote: Boolean): BranchInfo {
            val commit = walk.parseCommit(ref.objectId)
            val name = Repository.shortenRefName(ref.name)
            val tracking = if (remote) null else runCatching { BranchTrackingStatus.of(repository, name) }.getOrNull()
            val merged = headCommit != null && run {
                walk.reset()
                walk.isMergedInto(commit, headCommit)
            }
            return BranchInfo(
                name = name,
                isRemote = remote,
                isCurrent = ref.name == current,
                upstream = tracking?.remoteTrackingBranch?.let(Repository::shortenRefName),
                ahead = tracking?.aheadCount ?: 0,
                behind = tracking?.behindCount ?: 0,
                lastCommit = commit.toInfo(),
                isMerged = merged,
            )
        }
        val local = git.branchList().call().map { info(it, remote = false) }.sortedBy { it.name }
        val remote = git.branchList().setListMode(ListBranchCommand.ListMode.REMOTE).call()
            .filterNot { it.name.endsWith("/" + Constants.HEAD) }
            .map { info(it, remote = true) }
            .sortedBy { it.name }
        local + remote
    }
}

/**
 * Creates branch [name] at [startPoint] (a branch, remote branch or commit; HEAD by default)
 * and switches to it when [checkout]. Starting from a remote branch makes it follow that one.
 */
fun GitClient.createBranch(dir: File, name: String, startPoint: String? = null, checkout: Boolean = true) =
    withGit(dir, "Could not create the branch") { git ->
        val repository = git.repository
        checkBranchName(name)
        if (repository.resolve(Constants.HEAD) == null) throw GitException("Make a first commit before creating branches")
        if (repository.exactRef(Constants.R_HEADS + name) != null) throw GitException("A branch named $name already exists")
        val start = startPoint ?: Constants.HEAD
        if (repository.resolve(start) == null) throw GitException("Unknown branch or commit $start")
        val mode = if (startPoint != null && repository.exactRef(Constants.R_REMOTES + startPoint) != null) {
            CreateBranchCommand.SetupUpstreamMode.TRACK
        } else {
            CreateBranchCommand.SetupUpstreamMode.NOTRACK
        }
        try {
            if (checkout) {
                git.checkout().setCreateBranch(true).setName(name).setStartPoint(start).setUpstreamMode(mode).call()
            } else {
                git.branchCreate().setName(name).setStartPoint(start).setUpstreamMode(mode).call()
            }
        } catch (e: RefAlreadyExistsException) {
            throw GitException("A branch named $name already exists")
        } catch (e: CheckoutConflictException) {
            throw localChangesInTheWay(e.conflictingPaths)
        }
        Unit
    }

/**
 * Switches to [name]. A remote branch ("origin/x") switches to local branch "x", created to
 * follow it when it does not exist. Uncommitted changes that do not collide are carried over;
 * changes that would be overwritten make it fail with nothing changed.
 */
fun GitClient.checkout(dir: File, name: String) = withGit(dir, "Could not switch branch") { git ->
    val repository = git.repository
    try {
        when {
            repository.exactRef(Constants.R_HEADS + name) != null -> git.checkout().setName(name).call()
            repository.exactRef(Constants.R_REMOTES + name) != null -> {
                val local = name.substringAfter('/')
                if (repository.exactRef(Constants.R_HEADS + local) != null) {
                    git.checkout().setName(local).call()
                } else {
                    git.checkout().setCreateBranch(true).setName(local).setStartPoint(name)
                        .setUpstreamMode(CreateBranchCommand.SetupUpstreamMode.TRACK).call()
                }
            }
            else -> throw GitException("There is no branch named $name")
        }
    } catch (e: CheckoutConflictException) {
        throw localChangesInTheWay(e.conflictingPaths)
    }
    Unit
}

fun GitClient.renameBranch(dir: File, from: String, to: String) = withGit(dir, "Could not rename the branch") { git ->
    checkBranchName(to)
    if (git.repository.exactRef(Constants.R_HEADS + to) != null) throw GitException("A branch named $to already exists")
    git.branchRename().setOldName(from).setNewName(to).call()
    Unit
}

/** Deletes local branch [name]; one with commits not merged into HEAD only with [force]. */
fun GitClient.deleteBranch(dir: File, name: String, force: Boolean = false) = withGit(dir, "Could not delete the branch") { git ->
    if (git.repository.exactRef(Constants.R_HEADS + name) == null) throw GitException("There is no branch named $name")
    try {
        git.branchDelete().setBranchNames(Constants.R_HEADS + name).setForce(force).call()
    } catch (e: CannotDeleteCurrentBranchException) {
        throw GitException("$name is the current branch; switch to another one first")
    } catch (e: NotMergedException) {
        throw GitException("$name has commits that are not merged into the current branch")
    }
    Unit
}

/** Merges branch [name] (local or remote) into the current branch; see [GitClient.mergeInto]. */
fun GitClient.merge(dir: File, name: String, identity: GitIdentity): MergeOutcome = withGit(dir, "Merge failed", identity) { git ->
    val repository = git.repository
    currentBranch(repository)
    val ref = repository.exactRef(Constants.R_HEADS + name)
        ?: repository.exactRef(Constants.R_REMOTES + name)
        ?: throw GitException("There is no branch named $name")
    val kind = if (ref.name.startsWith(Constants.R_REMOTES)) "remote-tracking branch" else "branch"
    mergeInto(git, ref.objectId, "Merge $kind '$name'")
}

private fun checkBranchName(name: String) {
    if (name.isBlank() || !Repository.isValidRefName(Constants.R_HEADS + name) || name.startsWith("-") || name == Constants.HEAD) {
        throw GitException("\"$name\" is not a valid branch name")
    }
}
