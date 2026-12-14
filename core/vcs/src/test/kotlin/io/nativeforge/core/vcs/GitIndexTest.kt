package io.nativeforge.core.vcs

import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class GitIndexTest {

    private val repos = GitTestRepos()
    private val client = repos.client

    @Test
    fun `status separates staged and unstaged changes`() {
        val dir = repos.repo()
        repos.write(dir, "src/main.c", "int main(void) { return 1; }\n")
        repos.write(dir, "src/util.c", "void util(void) {}\n")
        client.stage(dir, listOf("src/util.c"))

        val status = client.status(dir)
        assertEquals(mapOf("src/util.c" to FileChange.ADDED), status.staged)
        assertEquals(mapOf("src/main.c" to FileChange.MODIFIED), status.unstaged)
        assertEquals(setOf("src/main.c", "src/util.c"), status.changes.keys)
        assertEquals(RepoState.NORMAL, status.state)
    }

    @Test
    fun `a file changed again after staging is in both lists`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "one\n")
        client.stage(dir, listOf("README.md"))
        repos.write(dir, "README.md", "two\n")
        val status = client.status(dir)
        assertEquals(FileChange.MODIFIED, status.staged["README.md"])
        assertEquals(FileChange.MODIFIED, status.unstaged["README.md"])
    }

    @Test
    fun `commit takes only the staged files when some are staged`() {
        val dir = repos.repo()
        repos.write(dir, "src/main.c", "int main(void) { return 1; }\n")
        repos.write(dir, "README.md", "changed\n")
        client.stage(dir, listOf("README.md"))

        client.commit(dir, "Update readme", repos.me)

        val status = client.status(dir)
        assertEquals(setOf("src/main.c"), status.changes.keys)
        assertTrue(status.staged.isEmpty())
    }

    @Test
    fun `commit takes every change when nothing is staged`() {
        val dir = repos.repo()
        repos.write(dir, "src/main.c", "int main(void) { return 1; }\n")
        File(dir, "README.md").delete()
        repos.write(dir, "src/new.c", "\n")
        client.commit(dir, "Everything", repos.me)
        assertFalse(client.status(dir).hasChanges)
    }

    @Test
    fun `staging a deleted file stages the deletion and unstage brings it back to unstaged`() {
        val dir = repos.repo()
        File(dir, "README.md").delete()
        client.stage(dir, listOf("README.md"))
        assertEquals(FileChange.DELETED, client.status(dir).staged["README.md"])
        client.unstage(dir, listOf("README.md"))
        val status = client.status(dir)
        assertTrue(status.staged.isEmpty())
        assertEquals(FileChange.DELETED, status.unstaged["README.md"])
    }

    @Test
    fun `unstage works before the first commit`() {
        val dir = File(repos.root, "fresh").apply { mkdirs() }
        client.init(dir)
        repos.write(dir, "main.c", "\n")
        client.stage(dir, listOf("main.c"))
        assertEquals(FileChange.ADDED, client.status(dir).staged["main.c"])
        client.unstage(dir, listOf("main.c"))
        assertEquals(FileChange.UNTRACKED, client.status(dir).unstaged["main.c"])
    }

    @Test
    fun `amend replaces the last commit and keeps its parent`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "typo\n")
        client.commit(dir, "Fix tpyo", repos.me)
        val before = client.log(dir)
        repos.write(dir, "README.md", "typo fixed\n")

        client.commit(dir, "Fix typo", repos.me, amend = true)

        val after = client.log(dir)
        assertEquals(listOf("Fix typo", "Initial commit"), after.map { it.message })
        assertEquals(before[1].id, after[1].id)
        assertFalse(client.status(dir).hasChanges)
    }

    @Test
    fun `amend with a blank message keeps the old message`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "more\n")
        client.commit(dir, "", repos.me, amend = true)
        assertEquals(listOf("Initial commit"), client.log(dir).map { it.message })
    }

    @Test
    fun `a commit needs a message and a change`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "x\n")
        assertFailsWith<GitException> { client.commit(dir, "  ", repos.me) }
        client.commit(dir, "x", repos.me)
        assertTrue(assertFailsWith<GitException> { client.commit(dir, "again", repos.me) }.message!!.contains("Nothing to commit"))
    }

    @Test
    fun `ignore appends a pattern once and refuses paths outside the project`() {
        val dir = repos.repo()
        repos.write(dir, "out/app.bin", "x")
        assertTrue(client.ignore(dir, "out/"))
        assertFalse(client.ignore(dir, "out/"), "already listed")
        assertEquals("build/\nout/\n", repos.read(dir, ".gitignore"))
        assertFalse("out/app.bin" in client.status(dir).changes)
        assertFailsWith<GitException> { client.ignore(dir, "../secret") }
        assertFailsWith<GitException> { client.ignore(dir, "a\nb") }
    }

    @Test
    fun `ignore adds a line break when the file does not end with one`() {
        val dir = repos.repo()
        File(dir, ".gitignore").writeText("build/")
        client.ignore(dir, "*.o")
        assertEquals("build/\n*.o\n", repos.read(dir, ".gitignore"))
    }
}
