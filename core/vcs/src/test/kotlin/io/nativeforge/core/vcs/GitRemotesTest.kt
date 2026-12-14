package io.nativeforge.core.vcs

import org.eclipse.jgit.api.Git
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class GitRemotesTest {

    private val repos = GitTestRepos()
    private val client = repos.client

    /** A second working copy of [remote], as another device would have. */
    private fun cloneOf(remote: String, name: String): File =
        File(repos.root, name).also { client.cloneFrom(remote, it, null, null, {}, { false }) }

    @Test
    fun `addresses are checked like a clone's`() {
        val strict = GitClient(File(repos.root, "strict-home"))
        val dir = repos.repo()
        assertFailsWith<GitException> { strict.setRemote(dir, "origin", "http://example.com/a.git") }
        assertFailsWith<GitException> { strict.setRemote(dir, "origin", "https://user:token@example.com/a.git") }
        assertFailsWith<GitException> { strict.setRemote(dir, "origin", "/sdcard/repo") }
        assertFailsWith<GitException> { strict.setRemote(dir, "bad name", "https://example.com/a.git") }
        assertTrue(strict.remotes(dir).isEmpty())

        strict.setRemote(dir, "origin", "https://example.com/a.git")
        strict.setRemote(dir, "backup", "https://example.org/b.git")
        strict.setRemote(dir, "origin", "https://example.com/renamed.git")
        assertEquals(
            listOf(RemoteInfo("origin", "https://example.com/renamed.git"), RemoteInfo("backup", "https://example.org/b.git")),
            strict.remotes(dir),
        )
        assertEquals("https://example.com/renamed.git", strict.currentRemoteUrl(dir))
        strict.removeRemote(dir, "backup")
        assertEquals(listOf("origin"), strict.remotes(dir).map { it.name })
    }

    @Test
    fun `push without a remote explains what to do`() {
        val dir = repos.repo()
        assertEquals(null, client.currentRemoteUrl(dir))
        assertTrue(assertFailsWith<GitException> { client.push(dir, null) }.message!!.contains("no remote named origin"))
    }

    @Test
    fun `the first push of a branch makes it follow the remote so pull works`() {
        val remote = repos.bare()
        val mine = repos.repo("mine")
        client.setRemote(mine, "origin", remote)
        client.push(mine, null)
        assertEquals("origin/main", client.status(mine).upstream)

        val theirs = cloneOf(remote, "theirs")
        repos.write(theirs, "theirs.c", "\n")
        client.commitAll(theirs, "Theirs", repos.me)
        client.push(theirs, null)

        assertEquals("1 branch updated", client.fetch(mine))
        assertEquals(1, client.status(mine).behind)
        assertEquals(MergeStatus.FAST_FORWARD, client.pull(mine, null, repos.me).status)
        assertTrue(File(mine, "theirs.c").exists())
        assertEquals(0, client.status(mine).behind)

        repos.write(mine, "mine.c", "\n")
        client.commitAll(mine, "Mine", repos.me)
        assertEquals(1, client.status(mine).ahead)
        client.push(mine, null)
        assertEquals(0, client.status(mine).ahead)
    }

    @Test
    fun `a pull that conflicts can be aborted`() {
        val remote = repos.bare()
        val mine = repos.repo("mine")
        client.setRemote(mine, "origin", remote)
        client.push(mine, null)
        val theirs = cloneOf(remote, "theirs")
        repos.write(theirs, "README.md", "theirs\n")
        client.commitAll(theirs, "Theirs", repos.me)
        client.push(theirs, null)

        repos.write(mine, "README.md", "mine\n")
        client.commitAll(mine, "Mine", repos.me)
        val outcome = client.pull(mine, null, repos.me)
        assertEquals(MergeOutcome(MergeStatus.CONFLICTS, listOf("README.md")), outcome)
        assertEquals(RepoState.MERGING, client.status(mine).state)

        client.abortMerge(mine)
        val status = client.status(mine)
        assertEquals(RepoState.NORMAL, status.state)
        assertFalse(status.hasChanges)
        assertEquals("mine\n", repos.read(mine, "README.md"))
        assertFailsWith<GitException> { client.abortMerge(mine) }
    }

    @Test
    fun `a pull with local changes in the way changes nothing`() {
        val remote = repos.bare()
        val mine = repos.repo("mine")
        client.setRemote(mine, "origin", remote)
        client.push(mine, null)
        val theirs = cloneOf(remote, "theirs")
        repos.write(theirs, "README.md", "theirs\n")
        client.commitAll(theirs, "Theirs", repos.me)
        client.push(theirs, null)

        repos.write(mine, "README.md", "uncommitted\n")
        assertFailsWith<GitException> { client.pull(mine, null, repos.me) }
        assertEquals("uncommitted\n", repos.read(mine, "README.md"))
        assertEquals(RepoState.NORMAL, client.status(mine).state)
    }

    @Test
    fun `settings applied in memory never end up in a config the operation saves`() {
        // A repository made by stock git: no core.symlinks line.
        val dir = File(repos.root, "stock")
        Git.init().setDirectory(dir).setInitialBranch("main").call().use { git ->
            File(dir, "a.txt").writeText("a\n")
            git.add().addFilepattern(".").call()
            git.commit().setMessage("A").setAuthor("T", "t@example.com").setCommitter("T", "t@example.com").setSign(false).call()
        }
        val remote = repos.bare()
        client.setRemote(dir, "origin", remote)
        client.push(dir, null)
        client.createBranch(dir, "topic")
        val config = File(dir, ".git/config").readText()
        assertFalse(config.contains("symlinks"), config)
        assertTrue(config.contains("[branch \"main\"]"), "the upstream set by push is kept")
        assertTrue(config.contains("remote.git"), config)
    }

    @Test
    fun `removing a remote forgets its branches`() {
        val remote = repos.bare()
        val dir = repos.repo()
        client.setRemote(dir, "origin", remote)
        client.push(dir, null)
        assertTrue(client.branches(dir).any { it.name == "origin/main" })
        client.removeRemote(dir, "origin")
        assertTrue(client.branches(dir).none { it.isRemote })
        assertEquals(null, client.status(dir).upstream)
    }
}
