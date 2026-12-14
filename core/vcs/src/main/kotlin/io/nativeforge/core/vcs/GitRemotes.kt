package io.nativeforge.core.vcs

import org.eclipse.jgit.lib.Constants
import org.eclipse.jgit.lib.RefUpdate
import org.eclipse.jgit.transport.RemoteConfig
import org.eclipse.jgit.transport.URIish
import java.io.File

/*
 * Remotes: list, add, change and remove them, and fetch. Pull and push are in GitClient.
 * Addresses are checked like a clone's (HTTPS only, no user name or token in them).
 */

fun GitClient.remotes(dir: File): List<RemoteInfo> = withGit(dir, "Could not read the remotes") { git ->
    RemoteConfig.getAllRemoteConfigs(git.repository.config)
        .map { RemoteInfo(it.name, it.urIs.firstOrNull()?.toString().orEmpty()) }
        .sortedWith(compareBy({ it.name != Constants.DEFAULT_REMOTE_NAME }, { it.name }))
}

/** Adds remote [name] with [url], or changes its address when it exists. */
fun GitClient.setRemote(dir: File, name: String, url: String) = withGit(dir, "Could not save the remote") { git ->
    val trimmed = url.trim()
    if (!REMOTE_NAME.matches(name)) throw GitException("\"$name\" is not a valid remote name")
    remoteCheck(trimmed)?.let { throw GitException(it) }
    val exists = git.repository.config.getSubsections(REMOTE_SECTION).contains(name)
    if (exists) {
        git.remoteSetUrl().setRemoteName(name).setRemoteUri(URIish(trimmed)).call()
    } else {
        git.remoteAdd().setName(name).setUri(URIish(trimmed)).call()
    }
    Unit
}

/** Removes remote [name], its remote-tracking branches, and the upstream of branches that followed it. */
fun GitClient.removeRemote(dir: File, name: String) = withGit(dir, "Could not remove the remote") { git ->
    val repository = git.repository
    if (!repository.config.getSubsections(REMOTE_SECTION).contains(name)) throw GitException("There is no remote named $name")
    git.remoteRemove().setRemoteName(name).call()
    repository.refDatabase.getRefsByPrefix("${Constants.R_REMOTES}$name/").forEach { ref ->
        repository.updateRef(ref.name).apply { isForceUpdate = true }.delete().also {
            if (it != RefUpdate.Result.FORCED && it != RefUpdate.Result.NO_CHANGE) throw GitException("Could not delete ${ref.name}: $it")
        }
    }
    val config = repository.config
    config.getSubsections("branch").filter { config.getString("branch", it, "remote") == name }.forEach { branch ->
        config.unset("branch", branch, "remote")
        config.unset("branch", branch, "merge")
    }
    config.save()
    Unit
}

/**
 * Downloads new commits and branches from [remote] (the current branch's, or origin) without
 * changing local files; branches deleted on the server are pruned. Returns a short summary.
 */
fun GitClient.fetch(
    dir: File,
    remote: String? = null,
    credentials: GitCredentials? = null,
    onProgress: (GitProgress) -> Unit = {},
): String = withGit(dir, "Fetch failed") { git ->
    val name = remote ?: pullRemote(git.repository)
    requireHttpsRemote(git.repository, name)
    val updates = fetchFrom(git, name, credentials, onProgress).trackingRefUpdates
    if (updates.isEmpty()) "Up to date" else "${updates.size} branch${if (updates.size == 1) "" else "es"} updated"
}

private const val REMOTE_SECTION = "remote"
private val REMOTE_NAME = Regex("[A-Za-z0-9][A-Za-z0-9._-]{0,63}")

/** Address of the remote that pull, push and fetch use for the current branch (its own, or origin); null when there is none. */
fun GitClient.currentRemoteUrl(dir: File): String? = withGit(dir, "Could not read the remote") { git ->
    git.repository.config.getString(REMOTE_SECTION, pullRemote(git.repository), "url")
}

/**
 * Host name of the server that fetch, pull and push talk to for [remote] (the current branch's
 * remote, or origin, by default), as JGit will see it: `url.*.insteadOf` rewrites applied.
 * Sign-ins are looked up by this host, and the client only hands them to this host.
 */
fun GitClient.remoteHost(dir: File, remote: String? = null): String? = withGit(dir, "Could not read the remote") { git ->
    val name = remote ?: pullRemote(git.repository)
    RemoteConfig(git.repository.config, name).urIs.firstOrNull()?.let(::hostOf)
}
