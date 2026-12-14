package io.nativeforge.core.vcs

import org.eclipse.jgit.transport.CredentialItem
import org.eclipse.jgit.transport.CredentialsProvider
import org.eclipse.jgit.transport.URIish
import org.eclipse.jgit.transport.UsernamePasswordCredentialsProvider

/**
 * [credentials] for the server [host] only: JGit asks a provider for every address it talks
 * to (after redirects too), and this one answers nothing for any other host. A null [host]
 * stands for addresses without one (local repositories, in tests).
 */
internal class HostBoundCredentials(host: String?, credentials: GitCredentials) : CredentialsProvider() {
    private val host = host?.lowercase()
    private val delegate = UsernamePasswordCredentialsProvider(credentials.username, credentials.password)

    override fun isInteractive(): Boolean = false

    override fun supports(vararg items: CredentialItem): Boolean = delegate.supports(*items)

    override fun get(uri: URIish?, vararg items: CredentialItem): Boolean {
        if (uri == null || hostOf(uri) != host) return false
        return delegate.get(uri, *items)
    }
}

/** Lower-case host name of [uri], or null when it has none (a local path). */
internal fun hostOf(uri: URIish): String? = uri.host?.lowercase()?.takeIf { it.isNotBlank() }
