package io.nativeforge.core.vcs

import org.eclipse.jgit.lib.Constants
import org.eclipse.jgit.lib.RepositoryState
import java.io.File
import java.nio.file.Files

/*
 * The index ("staging area"): choosing what the next commit takes, committing, and .gitignore.
 */

/** Stages [paths] (files or folders, "." for everything), including deletions. Staging a conflicting file marks it resolved. */
fun GitClient.stage(dir: File, paths: List<String>) = withGit(dir, "Could not stage the changes") { git ->
    if (paths.isEmpty()) return@withGit
    paths.forEach { if (it != ".") checkRelativePath(it) }
    git.add().apply { paths.forEach { addFilepattern(it) } }.call()
    git.add().setUpdate(true).apply { paths.forEach { addFilepattern(it) } }.call()
    Unit
}

/** Takes [paths] out of the index: the changes stay in the files, unstaged. */
fun GitClient.unstage(dir: File, paths: List<String>) = withGit(dir, "Could not unstage the changes") { git ->
    if (paths.isEmpty()) return@withGit
    paths.forEach { if (it != ".") checkRelativePath(it) }
    if (git.repository.resolve(Constants.HEAD) == null) {
        // No commit to reset to: everything staged is new, so forget it in the index.
        git.rm().setCached(true).apply { paths.forEach { addFilepattern(it) } }.call()
    } else {
        git.reset().setRef(Constants.HEAD).apply { paths.forEach { addPath(if (it == ".") "" else it) } }.call()
    }
    Unit
}

/**
 * Commits the staged changes, or every change when nothing is staged. With [amend] the last
 * commit is replaced (a blank [message] keeps its message, its author stays). Hooks never run
 * and commits are never signed.
 */
fun GitClient.commit(dir: File, message: String, identity: GitIdentity, amend: Boolean = false): CommitInfo =
    withGit(dir, "Commit failed", identity) { git ->
        val repository = git.repository
        val status = git.status().call()
        if (status.conflicting.isNotEmpty()) {
            throw GitException("Resolve the conflicts in ${status.conflicting.sorted().joinToString()} first, then stage them")
        }
        val text = message.trim().ifEmpty {
            if (amend && repository.resolve(Constants.HEAD) != null) {
                org.eclipse.jgit.revwalk.RevWalk(repository).use { it.parseCommit(repository.resolve(Constants.HEAD)).fullMessage.trim() }
            } else {
                throw GitException("Write a commit message")
            }
        }
        val anyStaged = status.added.isNotEmpty() || status.changed.isNotEmpty() || status.removed.isNotEmpty()
        val finishing = repository.repositoryState != RepositoryState.SAFE
        if (!anyStaged) {
            if (status.isClean && !amend && !finishing) throw GitException("Nothing to commit")
            git.add().addFilepattern(".").call()
            git.add().addFilepattern(".").setUpdate(true).call()
        }
        if (amend && repository.resolve(Constants.HEAD) == null) throw GitException("There is no commit to amend yet")
        val command = git.commit()
            .setMessage(text)
            .setCommitter(identity.name, identity.email)
            .setNoVerify(true)
            .setSign(false)
            .setAmend(amend)
        if (!amend) command.setAuthor(identity.name, identity.email)
        command.call().toInfo()
    }

/**
 * Adds [pattern] to the project's root .gitignore. Returns false when the file already lists
 * it. The pattern is a path relative to the project ("out/", "*.o").
 */
fun GitClient.ignore(dir: File, pattern: String): Boolean = wrap("Could not update .gitignore") {
    val line = pattern.trim()
    checkRelativePath(line.removePrefix("/").ifEmpty { "/" })
    val file = File(dir, Constants.GITIGNORE_FILENAME)
    if (Files.isSymbolicLink(file.toPath())) throw GitException(".gitignore is a link; NativeForge does not follow it")
    val text = if (file.isFile) file.readText() else ""
    if (text.lines().any { it.trim() == line }) return@wrap false
    val separator = if (text.isEmpty() || text.endsWith("\n")) "" else "\n"
    file.appendText("$separator$line\n")
    true
}
