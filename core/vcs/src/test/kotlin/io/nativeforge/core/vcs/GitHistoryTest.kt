package io.nativeforge.core.vcs

import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class GitHistoryTest {

    private val repos = GitTestRepos()
    private val client = repos.client

    @Test
    fun `log pages through the history`() {
        val dir = repos.repo()
        (1..5).forEach { repos.write(dir, "f$it.c", "\n"); client.commitAll(dir, "Commit $it", repos.me) }
        assertEquals(listOf("Commit 5", "Commit 4"), client.log(dir, max = 2).map { it.message })
        assertEquals(listOf("Commit 3", "Commit 2"), client.log(dir, max = 2, skip = 2).map { it.message })
        assertEquals(6, client.log(dir).size)
    }

    @Test
    fun `details list the files a commit changed, renames included`() {
        val dir = repos.repo()
        val root = client.commitDetails(dir, client.log(dir).single().id)
        assertEquals(emptyList(), root.parents)
        assertEquals(setOf(".gitignore", "README.md", "src/main.c"), root.files.map { it.path }.toSet())
        assertTrue(root.files.all { it.change == FileChange.ADDED })

        File(dir, "src/main.c").renameTo(File(dir, "src/app.c"))
        repos.write(dir, "README.md", "changed\n")
        repos.write(dir, "new.c", "\n")
        File(dir, ".gitignore").delete()
        client.commitAll(dir, "Rename\n\nLonger body.", repos.me)

        val details = client.commitDetails(dir, client.log(dir).first().shortId)
        assertEquals("Rename\n\nLonger body.", details.fullMessage)
        assertEquals("tester@example.com", details.authorEmail)
        assertEquals(1, details.parents.size)
        assertEquals(
            setOf(
                CommitFile("src/app.c", FileChange.RENAMED, "src/main.c"),
                CommitFile("README.md", FileChange.MODIFIED),
                CommitFile("new.c", FileChange.ADDED),
                CommitFile(".gitignore", FileChange.DELETED),
            ),
            details.files.toSet(),
        )
        val diff = client.commitDiff(dir, details.commit.id, "README.md")
        assertTrue("-demo" in diff && "+changed" in diff, diff)
        assertTrue("rename from src/main.c" in client.commitDiff(dir, details.commit.id, "src/main.c"))
        assertFailsWith<GitException> { client.commitDetails(dir, "0123456789abcdef") }
    }

    @Test
    fun `revert makes a commit that undoes another`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "bad change\n")
        client.commitAll(dir, "Bad", repos.me)
        val bad = client.log(dir).first().id
        repos.write(dir, "other.c", "\n")
        client.commitAll(dir, "Other", repos.me)

        assertEquals(MergeStatus.MERGED, client.revert(dir, bad, repos.me).status)
        assertEquals("demo\n", repos.read(dir, "README.md"))
        assertTrue(File(dir, "other.c").exists())
        val revert = client.log(dir).first()
        assertTrue(revert.message.startsWith("Revert \"Bad\""), revert.message)
        assertEquals("Tester", revert.author)
    }

    @Test
    fun `a conflicting revert can be aborted`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "one\n")
        client.commitAll(dir, "One", repos.me)
        val one = client.log(dir).first().id
        repos.write(dir, "README.md", "two\n")
        client.commitAll(dir, "Two", repos.me)

        val outcome = client.revert(dir, one, repos.me)
        assertEquals(MergeOutcome(MergeStatus.CONFLICTS, listOf("README.md")), outcome)
        assertEquals(RepoState.REVERTING, client.status(dir).state)
        client.abortMerge(dir)
        assertEquals(RepoState.NORMAL, client.status(dir).state)
        assertEquals("two\n", repos.read(dir, "README.md"))
    }

    @Test
    fun `undo last commit keeps its changes staged`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "oops\n")
        client.commitAll(dir, "Oops", repos.me)

        val undone = client.undoLastCommit(dir)
        assertEquals("Oops", undone.message)
        assertEquals(listOf("Initial commit"), client.log(dir).map { it.message })
        assertEquals("oops\n", repos.read(dir, "README.md"))
        assertEquals(FileChange.MODIFIED, client.status(dir).staged["README.md"])
    }

    @Test
    fun `the first commit cannot be undone`() {
        val dir = repos.repo()
        val error = assertFailsWith<GitException> { client.undoLastCommit(dir) }
        assertTrue(error.message!!.contains("first commit"), error.message)
        assertEquals(1, client.log(dir).size)
        assertFalse(client.status(dir).hasChanges)
    }
}
