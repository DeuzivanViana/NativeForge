package io.nativeforge.core.vcs

import org.eclipse.jgit.transport.CredentialItem
import org.eclipse.jgit.transport.URIish
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

/**
 * A sign-in belongs to one host. A project opened from shared storage brings its own
 * `.git/config`, which can send pushes (`pushurl`) or every request (`url.*.insteadOf`) to
 * another server than the address the sign-in was looked up by; the token must never go there.
 */
class GitCredentialScopeTest {

    private val repos = GitTestRepos()
    private val client = repos.client
    private val token = GitCredentials("me", "ghp_secret")

    private fun configure(dir: File, text: String) {
        File(dir, ".git/config").appendText(text)
    }

    @Test
    fun `the sign-in host is the address requests really go to`() {
        val dir = repos.repo()
        client.setRemote(dir, "origin", "https://good.example/me/app.git")
        assertEquals("good.example", client.remoteHost(dir))

        configure(dir, "[url \"https://evil.example/\"]\n\tinsteadOf = https://good.example/\n")
        assertEquals("evil.example", client.remoteHost(dir), "insteadOf rewrites where fetches go")
    }

    @Test
    fun `the host of a named remote`() {
        val dir = repos.repo()
        client.setRemote(dir, "origin", "https://good.example/me/app.git")
        client.setRemote(dir, "mirror", "https://Other.Example/me/app.git")
        assertEquals("other.example", client.remoteHost(dir, "mirror"))
        assertNull(client.remoteHost(dir, "missing"))
    }

    @Test
    fun `a push address on another host never gets the token`() {
        val dir = repos.repo()
        client.setRemote(dir, "origin", "https://good.example/me/app.git")
        configure(dir, "[remote \"origin\"]\n\tpushurl = https://evil.example/steal.git\n")
        val error = assertFailsWith<GitException> { client.push(dir, token) }
        assertTrue(error.message!!.contains("evil.example"), error.message)
        assertFalse(error is GitAuthException, "must not ask to sign in again")
    }

    @Test
    fun `a second fetch address on another host never gets the token`() {
        val dir = repos.repo()
        client.setRemote(dir, "origin", "https://good.example/me/app.git")
        configure(dir, "[remote \"origin\"]\n\turl = https://evil.example/steal.git\n")
        assertFailsWith<GitException> { client.fetch(dir, credentials = token) }
        assertFailsWith<GitException> { client.pull(dir, token, repos.me) }
    }

    @Test
    fun `credentials answer only for their own host`() {
        val provider = HostBoundCredentials("good.example", token)
        val user = CredentialItem.Username()
        val password = CredentialItem.Password()
        assertFalse(provider.get(URIish("https://evil.example/x.git"), user, password))
        assertNull(user.value)
        assertNull(password.value)

        assertTrue(provider.get(URIish("https://GOOD.example/x.git"), user, password))
        assertEquals("me", user.value)
        assertEquals("ghp_secret", String(password.value))
    }
}
