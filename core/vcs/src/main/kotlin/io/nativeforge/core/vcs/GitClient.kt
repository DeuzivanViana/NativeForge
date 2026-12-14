package io.nativeforge.core.vcs

import io.nativeforge.core.common.SafeFiles
import org.eclipse.jgit.api.Git
import org.eclipse.jgit.api.MergeCommand
import org.eclipse.jgit.api.MergeResult
import org.eclipse.jgit.api.errors.CheckoutConflictException
import org.eclipse.jgit.api.errors.GitAPIException
import org.eclipse.jgit.api.errors.TransportException
import org.eclipse.jgit.diff.DiffFormatter
import org.eclipse.jgit.lib.BatchingProgressMonitor
import org.eclipse.jgit.lib.BranchConfig
import org.eclipse.jgit.lib.BranchTrackingStatus
import org.eclipse.jgit.lib.ConfigConstants
import org.eclipse.jgit.lib.Constants
import org.eclipse.jgit.lib.ObjectId
import org.eclipse.jgit.lib.Repository
import org.eclipse.jgit.lib.RepositoryState
import org.eclipse.jgit.lib.SubmoduleConfig
import org.eclipse.jgit.revwalk.RevCommit
import org.eclipse.jgit.revwalk.RevWalk
import org.eclipse.jgit.storage.file.FileBasedConfig
import org.eclipse.jgit.storage.file.FileRepositoryBuilder
import org.eclipse.jgit.transport.CredentialsProvider
import org.eclipse.jgit.transport.FetchResult
import org.eclipse.jgit.transport.RefSpec
import org.eclipse.jgit.transport.RemoteConfig
import org.eclipse.jgit.transport.URIish
import org.eclipse.jgit.treewalk.AbstractTreeIterator
import org.eclipse.jgit.treewalk.CanonicalTreeParser
import org.eclipse.jgit.treewalk.EmptyTreeIterator
import org.eclipse.jgit.treewalk.FileTreeIterator
import org.eclipse.jgit.treewalk.TreeWalk
import org.eclipse.jgit.treewalk.filter.PathFilter
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.file.Files

/**
 * Git operations NativeForge offers, implemented with JGit (pure Java, no git binary).
 * Every function blocks; call them from a background dispatcher.
 *
 * This file holds the repository plumbing, status, clone, pull and push; branches, history,
 * the index, remotes, stashes and tags are extensions in the other `Git*.kt` files.
 *
 * @param remoteCheck returns an error for a remote address the client must not talk to.
 *   Always [GitUrls.validate] (HTTPS only) in the app; tests pass one that accepts local
 *   repositories.
 */
class GitClient internal constructor(
    private val homeDir: File,
    internal val remoteCheck: (String) -> String?,
) {
    constructor(homeDir: File) : this(homeDir, GitUrls::validate)

    init {
        JGitSetup.install(homeDir)
    }

    fun isRepository(dir: File): Boolean = File(dir, Constants.DOT_GIT).isDirectory

    /**
     * Clones [url] into [target], which must not exist yet. Submodules are not cloned,
     * symbolic links are checked out as plain files (see [NoHooksFs]) and hooks never run, so a repository
     * cannot point files outside [target] or execute code just by being cloned.
     */
    fun clone(
        url: String,
        target: File,
        branch: String? = null,
        credentials: GitCredentials? = null,
        onProgress: (GitProgress) -> Unit = {},
        isCancelled: () -> Boolean = { false },
    ) {
        GitUrls.validate(url)?.let { throw GitException(it) }
        cloneFrom(url.trim(), target, branch, credentials, onProgress, isCancelled)
    }

    /** [clone] without the address check; tests clone local repositories through it. */
    internal fun cloneFrom(
        uri: String,
        target: File,
        branch: String?,
        credentials: GitCredentials?,
        onProgress: (GitProgress) -> Unit,
        isCancelled: () -> Boolean,
    ) {
        if (target.exists()) throw GitException("${target.name} already exists")
        try {
            val git = Git.cloneRepository()
                .setURI(uri)
                .setDirectory(target)
                .setFs(JGitSetup.fs(homeDir))
                .setCloneSubmodules(false)
                .setTimeout(TIMEOUT_SECONDS)
                .setProgressMonitor(Monitor(onProgress, isCancelled))
                .setCredentialsProvider(credentials?.let { HostBoundCredentials(hostOf(URIish(uri)), it) })
                .apply { if (!branch.isNullOrBlank()) setBranch(branch.trim()) }
                .call()
            git.use { excludeLocally(it.repository, listOf("build/", "nativeforge.json")) }
            removeSymlinks(target)
        } catch (e: Exception) {
            SafeFiles.deleteTree(target)
            throw e.toGitException("Clone failed")
        }
    }

    /** Creates a repository in [dir] with a .gitignore for NativeForge's build folder. */
    fun init(dir: File) {
        wrap("Could not create the repository") {
            Git.init().setDirectory(dir).setFs(JGitSetup.fs(homeDir)).setInitialBranch("main").call().close()
            val ignore = File(dir, ".gitignore")
            if (!ignore.exists()) ignore.writeText("build/\n")
        }
    }

    fun status(dir: File): GitStatus = withGit(dir, "Could not read the repository status") { git -> readStatus(git) }

    /** Unified diff of [path] (relative to the repository root) between the last commit and the working tree. */
    fun diff(dir: File, path: String): String = withGit(dir, "Could not compute the diff") { git ->
        val out = ByteArrayOutputStream()
        DiffFormatter(out).use { formatter ->
            formatter.setRepository(git.repository)
            formatter.pathFilter = PathFilter.create(path)
            formatter.format(headTree(git.repository), FileTreeIterator(git.repository))
        }
        out.toString(Charsets.UTF_8.name())
    }

    /** Stages every change (new, modified and deleted files) and commits it. */
    fun commitAll(dir: File, message: String, identity: GitIdentity): CommitInfo {
        stage(dir, listOf("."))
        return commit(dir, message, identity)
    }

    /** Restores [path] to its last committed content; a file the last commit does not have is deleted. */
    fun discard(dir: File, path: String) = withGit(dir, "Could not discard the changes") { git ->
        checkRelativePath(path)
        val repository = git.repository
        val inHead = repository.resolve("HEAD^{tree}")?.let { tree ->
            TreeWalk.forPath(repository, path, tree) != null
        } ?: false
        if (inHead) {
            git.checkout().setStartPoint(Constants.HEAD).addPath(path).call()
        } else {
            // New or only staged: forget it in the index (if it is there) and delete it.
            runCatching { git.rm().setCached(true).addFilepattern(path).call() }
            val file = File(dir, path)
            if (file.canonicalPath.startsWith(dir.canonicalPath + File.separator)) file.delete()
        }
        Unit
    }

    /**
     * Fetches the current branch's remote and merges the branch it follows. Merge commits get
     * [identity]. Conflicts leave the repository merging, with markers in the files (see
     * [abortMerge]). A true merge needs a clean working tree, so that aborting it can never
     * lose uncommitted work; a fast-forward keeps local changes that do not collide.
     */
    fun pull(
        dir: File,
        credentials: GitCredentials? = null,
        identity: GitIdentity? = null,
        onProgress: (GitProgress) -> Unit = {},
    ): MergeOutcome = withGit(dir, "Pull failed", identity) { git ->
        val repository = git.repository
        val branch = currentBranch(repository)
        val remote = pullRemote(repository)
        requireHttpsRemote(repository, remote)
        fetchFrom(git, remote, credentials, onProgress)
        val tracking = BranchConfig(repository.config, branch).remoteTrackingBranch
            ?: "${Constants.R_REMOTES}$remote/$branch"
        val upstream = repository.exactRef(tracking)
            ?: throw GitException("$remote has no branch named ${tracking.substringAfterLast("$remote/")}. Push this branch first.")
        mergeInto(git, upstream.objectId, "Merge branch '${Repository.shortenRefName(tracking).substringAfter('/')}' of $remote")
    }

    /**
     * Pushes the current branch to the branch it follows, or to a branch of the same name on
     * its remote (origin by default), which it then follows, so pull works on a new branch.
     */
    fun push(
        dir: File,
        credentials: GitCredentials?,
        pushTags: Boolean = false,
        onProgress: (GitProgress) -> Unit = {},
    ): String = withGit(dir, "Push failed") { git ->
        val repository = git.repository
        val branch = currentBranch(repository)
        val config = BranchConfig(repository.config, branch)
        val remote = config.remote ?: Constants.DEFAULT_REMOTE_NAME
        requireHttpsRemote(repository, remote)
        val provider = scopedCredentials(repository, remote, credentials)
        val destination = config.merge ?: (Constants.R_HEADS + branch)
        val command = git.push()
            .setRemote(remote)
            .setRefSpecs(RefSpec(Constants.R_HEADS + branch + ":" + destination))
            .setTimeout(TIMEOUT_SECONDS)
            .setCredentialsProvider(provider)
            .setProgressMonitor(Monitor(onProgress) { false })
        if (pushTags) command.setPushTags()
        val updates = command.call().flatMap { it.remoteUpdates }
        val rejected = updates.filter { it.status.name.startsWith("REJECTED") }
        if (rejected.isNotEmpty()) {
            throw GitException("The remote rejected the push (${rejected.first().status.name.lowercase()}). Pull first.")
        }
        if (config.merge == null) {
            repository.config.apply {
                setString(ConfigConstants.CONFIG_BRANCH_SECTION, branch, ConfigConstants.CONFIG_KEY_REMOTE, remote)
                setString(ConfigConstants.CONFIG_BRANCH_SECTION, branch, ConfigConstants.CONFIG_KEY_MERGE, destination)
                save()
            }
        }
        updates.joinToString { "${Repository.shortenRefName(it.remoteName)}: ${it.status.name.lowercase().replace('_', ' ')}" }
            .ifEmpty { "Nothing to push" }
    }

    /** URL of the remote named [name] (origin by default), if any. */
    fun remoteUrl(dir: File, name: String = Constants.DEFAULT_REMOTE_NAME): String? = withGit(dir, "Could not read the remote") { git ->
        git.repository.config.getString(ConfigConstants.CONFIG_REMOTE_SECTION, name, "url")
    }

    // ---- Shared with the other Git*.kt files ----

    internal fun readStatus(git: Git): GitStatus {
        val status = git.status().call()
        val staged = LinkedHashMap<String, FileChange>()
        status.added.forEach { staged[it] = FileChange.ADDED }
        status.changed.forEach { staged[it] = FileChange.MODIFIED }
        status.removed.forEach { staged[it] = FileChange.DELETED }
        val unstaged = LinkedHashMap<String, FileChange>()
        status.modified.forEach { unstaged[it] = FileChange.MODIFIED }
        status.missing.forEach { unstaged[it] = FileChange.DELETED }
        status.untracked.forEach { unstaged[it] = FileChange.UNTRACKED }
        status.conflicting.forEach {
            staged.remove(it)
            unstaged[it] = FileChange.CONFLICTING
        }
        val changes = HashMap<String, FileChange>(staged)
        unstaged.forEach { (path, change) ->
            // A new file edited again after staging is still new.
            if (!(staged[path] == FileChange.ADDED && change == FileChange.MODIFIED)) changes[path] = change
        }
        val repository = git.repository
        val head = repository.resolve(Constants.HEAD)
        val branch = repository.branch
        val detached = head != null && branch == head.name
        val tracking = if (branch != null && head != null && !detached) {
            runCatching { BranchTrackingStatus.of(repository, branch) }.getOrNull()
        } else {
            null
        }
        return GitStatus(
            branch = if (detached) branch?.take(7) else branch,
            changes = changes.toSortedMap(),
            isEmpty = head == null,
            staged = staged.toSortedMap(),
            unstaged = unstaged.toSortedMap(),
            state = repository.repositoryState.toRepoState(),
            upstream = tracking?.remoteTrackingBranch?.let(Repository::shortenRefName),
            ahead = tracking?.aheadCount ?: 0,
            behind = tracking?.behindCount ?: 0,
        )
    }

    /** The checked-out branch; fails before the first commit and on a detached HEAD. */
    internal fun currentBranch(repository: Repository): String {
        if (repository.resolve(Constants.HEAD) == null) throw GitException("Make a first commit before this")
        val full = repository.fullBranch
        if (full == null || !full.startsWith(Constants.R_HEADS)) throw GitException("Switch to a branch first (HEAD is detached)")
        return Repository.shortenRefName(full)
    }

    /** The remote `git pull` fetches from: the current branch's, or origin. */
    internal fun pullRemote(repository: Repository): String =
        repository.branch?.let { BranchConfig(repository.config, it).remote } ?: Constants.DEFAULT_REMOTE_NAME

    /**
     * Fetch, pull and push only talk to HTTPS servers. Every address of the remote is checked as JGit
     * will use it (after `url.*.insteadOf` rewriting, push URLs included), because a project
     * opened from shared storage brings its own `.git/config`.
     */
    internal fun requireHttpsRemote(repository: Repository, remoteName: String) {
        val remote = RemoteConfig(repository.config, remoteName)
        val addresses = remote.urIs + remote.pushURIs
        if (addresses.isEmpty()) throw GitException("This repository has no remote named $remoteName. Add one under Remotes.")
        addresses.forEach { uri ->
            remoteCheck(uri.toString())?.let { throw GitException("The $remoteName remote is not supported: $it") }
        }
    }

    /**
     * Credentials for talking to [remoteName], bound to the host they were looked up by
     * ([remoteHost]): every address of the remote (push URLs and `insteadOf` rewrites included)
     * must be on that host, or the operation stops before anything is sent; JGit is also only
     * given them for that host, so a redirect to another server gets nothing either.
     */
    internal fun scopedCredentials(repository: Repository, remoteName: String, credentials: GitCredentials?): CredentialsProvider? {
        credentials ?: return null
        val remote = RemoteConfig(repository.config, remoteName)
        val first = remote.urIs.firstOrNull()
            ?: throw GitException("This repository has no remote named $remoteName. Add one under Remotes.")
        val host = hostOf(first)
        (remote.urIs + remote.pushURIs).firstOrNull { hostOf(it) != host }?.let { other ->
            throw GitException(
                "The $remoteName remote also sends to ${hostOf(other) ?: other.toString()}, not only to $host. " +
                    "NativeForge will not send your $host sign-in there; check the remote's addresses under Remotes.",
            )
        }
        return HostBoundCredentials(host, credentials)
    }

    /** Fetch without submodules (their remotes are not checked by [requireHttpsRemote]); prunes deleted branches. */
    internal fun fetchFrom(git: Git, remote: String, credentials: GitCredentials?, onProgress: (GitProgress) -> Unit): FetchResult {
        val provider = scopedCredentials(git.repository, remote, credentials)
        return git.fetch()
            .setRemote(remote)
            .setRemoveDeletedRefs(true)
            .setRecurseSubmodules(SubmoduleConfig.FetchRecurseSubmodulesMode.NO)
            .setTimeout(TIMEOUT_SECONDS)
            .setCredentialsProvider(provider)
            .setProgressMonitor(Monitor(onProgress) { false })
            .call()
    }

    /**
     * Merges [other] into HEAD. Already merged: nothing happens. Fast-forward: allowed with local
     * changes (JGit refuses when they collide). A real merge: only with no uncommitted change to a
     * tracked file, so [abortMerge] (a hard reset) can only drop what the merge brought.
     */
    internal fun mergeInto(git: Git, other: ObjectId, message: String): MergeOutcome {
        val repository = git.repository
        val head = repository.resolve(Constants.HEAD) ?: throw GitException("Make a first commit before merging")
        if (repository.repositoryState != RepositoryState.SAFE) {
            throw GitException("Finish or abort the operation in progress first")
        }
        RevWalk(repository).use { walk ->
            val headCommit = walk.parseCommit(head)
            val otherCommit = walk.parseCommit(other)
            if (walk.isMergedInto(otherCommit, headCommit)) return MergeOutcome(MergeStatus.UP_TO_DATE)
            walk.reset()
            if (!walk.isMergedInto(headCommit, otherCommit)) requireNoTrackedChanges(git, "merging")
        }
        val result = try {
            git.merge().include(other).setCommit(true).setFastForward(MergeCommand.FastForwardMode.FF).setMessage(message).call()
        } catch (e: CheckoutConflictException) {
            throw localChangesInTheWay(e.conflictingPaths)
        }
        return result.toOutcome()
    }

    internal fun requireNoTrackedChanges(git: Git, action: String) {
        val status = git.status().call()
        val changed = status.uncommittedChanges
        if (changed.isNotEmpty()) {
            throw GitException("Commit or stash your changes before $action (${changed.sorted().take(3).joinToString()}${if (changed.size > 3) ", …" else ""})")
        }
    }

    internal fun localChangesInTheWay(paths: Collection<String>?): GitException = GitException(
        "Your changes to ${paths.orEmpty().sorted().take(3).joinToString().ifEmpty { "some files" }} would be overwritten. Commit or stash them first.",
    )

    internal fun MergeResult.toOutcome(): MergeOutcome = when (mergeStatus) {
        MergeResult.MergeStatus.ALREADY_UP_TO_DATE -> MergeOutcome(MergeStatus.UP_TO_DATE)
        MergeResult.MergeStatus.FAST_FORWARD, MergeResult.MergeStatus.FAST_FORWARD_SQUASHED -> MergeOutcome(MergeStatus.FAST_FORWARD)
        MergeResult.MergeStatus.MERGED, MergeResult.MergeStatus.MERGED_SQUASHED,
        MergeResult.MergeStatus.MERGED_NOT_COMMITTED, MergeResult.MergeStatus.MERGED_SQUASHED_NOT_COMMITTED,
        -> MergeOutcome(MergeStatus.MERGED)
        MergeResult.MergeStatus.CONFLICTING -> MergeOutcome(MergeStatus.CONFLICTS, conflicts.orEmpty().keys.sorted())
        MergeResult.MergeStatus.FAILED -> throw localChangesInTheWay(failingPaths?.keys)
        MergeResult.MergeStatus.CHECKOUT_CONFLICT -> throw localChangesInTheWay(checkoutConflicts)
        else -> throw GitException("Merge did not complete: ${mergeStatus.toString().lowercase()}")
    }

    internal fun RevCommit.toInfo() = CommitInfo(name, name.take(7), shortMessage, authorIdent.name, commitTime * 1000L)

    internal fun headTree(repository: Repository): AbstractTreeIterator {
        val tree = repository.resolve("HEAD^{tree}") ?: return EmptyTreeIterator()
        return repository.newObjectReader().use { reader -> CanonicalTreeParser(null, reader, tree) }
    }

    /**
     * Opens the repository in [dir] for [block]. Safety settings and [identity] are applied to
     * this use only: when an operation saves the repository's config (a new branch, a remote),
     * they are taken back out of the file afterwards.
     */
    internal fun <T> withGit(dir: File, failure: String, identity: GitIdentity? = null, block: (Git) -> T): T = wrap(failure) {
        val repository = FileRepositoryBuilder()
            .setFS(JGitSetup.fs(homeDir))
            .setGitDir(File(dir, Constants.DOT_GIT))
            .setWorkTree(dir)
            .setMustExist(true)
            .build()
        val config = repository.config
        val overrides = buildList {
            // Repositories the IDE created say core.symlinks=false, but one made by another tool (git
            // in the terminal, a copied folder) usually says nothing, which JGit reads as true: a pull
            // or a discard would then create real links, pointing anywhere (the app's signing keys).
            add(Triple(ConfigConstants.CONFIG_CORE_SECTION, ConfigConstants.CONFIG_KEY_SYMLINKS, "false"))
            // Merge, revert and stash commits take the author from the config, not from a parameter.
            if (identity != null) {
                add(Triple(ConfigConstants.CONFIG_USER_SECTION, ConfigConstants.CONFIG_KEY_NAME, identity.name))
                add(Triple(ConfigConstants.CONFIG_USER_SECTION, ConfigConstants.CONFIG_KEY_EMAIL, identity.email))
            }
        }
        val configFile = File(repository.directory, Constants.CONFIG)
        val savedBefore = configFile.readTextOrNull()
        val original = overrides.map { (section, key) -> config.getString(section, null, key) }
        overrides.forEach { (section, key, value) -> config.setString(section, null, key, value) }
        try {
            Git(repository).use(block)
        } finally {
            if (configFile.readTextOrNull() != savedBefore) restoreConfig(configFile, overrides, original)
        }
    }

    private fun restoreConfig(file: File, overrides: List<Triple<String, String, String>>, original: List<String?>) {
        val onDisk = FileBasedConfig(file, JGitSetup.fs(homeDir)).apply { load() }
        overrides.forEachIndexed { i, (section, key) ->
            val value = original[i]
            if (value == null) onDisk.unset(section, null, key) else onDisk.setString(section, null, key, value)
        }
        onDisk.save()
    }

    internal inline fun <T> wrap(failure: String, block: () -> T): T =
        try {
            block()
        } catch (e: GitException) {
            throw e
        } catch (e: Exception) {
            throw e.toGitException(failure)
        }

    private fun Exception.toGitException(failure: String): GitException = when {
        this is GitException -> this
        this is TransportException && isAuthFailure() ->
            GitAuthException("$failure: the server asked for a sign-in. Enter your user name and an access token.", this)
        this is TransportException -> GitException("$failure: ${message ?: "network error"}", this)
        else -> GitException("$failure: ${message ?: javaClass.simpleName}", this)
    }

    private fun Exception.isAuthFailure(): Boolean = generateSequence(this as Throwable) { it.cause }.any { e ->
        val text = e.message.orEmpty()
        listOf("not authorized", "authentication", "401").any { text.contains(it, ignoreCase = true) }
    }

    /** Adds patterns to .git/info/exclude: ignored locally without touching the project's .gitignore. */
    private fun excludeLocally(repository: Repository, patterns: List<String>) {
        val exclude = File(repository.directory, "info/exclude")
        exclude.parentFile.mkdirs()
        val existing = if (exclude.isFile) exclude.readLines() else emptyList()
        val missing = patterns.filterNot { it in existing }
        if (missing.isNotEmpty()) exclude.appendText(missing.joinToString("\n", prefix = if (existing.isEmpty()) "" else "\n", postfix = "\n"))
    }

    /** Defence in depth: no symbolic link may survive in a cloned tree. */
    private fun removeSymlinks(root: File) {
        root.walkTopDown()
            .onEnter { !Files.isSymbolicLink(it.toPath()) }
            .filter { Files.isSymbolicLink(it.toPath()) }
            .toList()
            .forEach { Files.deleteIfExists(it.toPath()) }
    }

    private class Monitor(
        private val onProgress: (GitProgress) -> Unit,
        private val cancelled: () -> Boolean,
    ) : BatchingProgressMonitor() {
        override fun onUpdate(taskName: String, workCurr: Int) = onProgress(GitProgress(taskName, null))
        override fun onEndTask(taskName: String, workCurr: Int) = onProgress(GitProgress(taskName, null))
        override fun onUpdate(taskName: String, workCurr: Int, workTotal: Int, percentDone: Int) =
            onProgress(GitProgress(taskName, percentDone))
        override fun onEndTask(taskName: String, workCurr: Int, workTotal: Int, percentDone: Int) =
            onProgress(GitProgress(taskName, percentDone))
        override fun isCancelled(): Boolean = cancelled()
    }

    internal companion object {
        const val TIMEOUT_SECONDS = 60
    }
}

private fun File.readTextOrNull(): String? = if (isFile) readText() else null

private fun RepositoryState.toRepoState(): RepoState = when (this) {
    RepositoryState.SAFE -> RepoState.NORMAL
    RepositoryState.MERGING, RepositoryState.MERGING_RESOLVED -> RepoState.MERGING
    RepositoryState.REVERTING, RepositoryState.REVERTING_RESOLVED -> RepoState.REVERTING
    RepositoryState.CHERRY_PICKING, RepositoryState.CHERRY_PICKING_RESOLVED -> RepoState.CHERRY_PICKING
    RepositoryState.REBASING, RepositoryState.REBASING_REBASING, RepositoryState.REBASING_MERGE,
    RepositoryState.REBASING_INTERACTIVE,
    -> RepoState.REBASING
    else -> RepoState.OTHER
}

/** Paths from the app are relative to the repository root and stay inside it. */
internal fun checkRelativePath(path: String) {
    val parts = path.replace('\\', '/').split('/')
    if (path.isBlank() || path.startsWith("/") || ".." in parts || '\n' in path || '\u0000' in path) {
        throw GitException("Not a path inside the project: $path")
    }
}
