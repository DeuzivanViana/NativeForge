package io.nativeforge.core.vcs

import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNotNull
import kotlin.test.assertTrue

class GitBranchesTest {

    private val repos = GitTestRepos()
    private val client = repos.client

    @Test
    fun `create switch and list branches`() {
        val dir = repos.repo()
        client.createBranch(dir, "feature")
        assertEquals("feature", client.status(dir).branch)
        repos.write(dir, "src/feature.c", "\n")
        client.commitAll(dir, "Feature", repos.me)

        client.checkout(dir, "main")
        assertFalse(File(dir, "src/feature.c").exists())

        val branches = client.branches(dir)
        assertEquals(listOf("feature", "main"), branches.map { it.name })
        assertTrue(branches.single { it.name == "main" }.isCurrent)
        val feature = branches.single { it.name == "feature" }
        assertEquals("Feature", feature.lastCommit?.message)
        assertFalse(feature.isMerged)
        assertTrue(branches.single { it.name == "main" }.isMerged)
    }

    @Test
    fun `a branch can start from another branch without switching`() {
        val dir = repos.repo()
        client.createBranch(dir, "old", checkout = false)
        repos.write(dir, "README.md", "newer\n")
        client.commitAll(dir, "Newer", repos.me)
        client.createBranch(dir, "fix", startPoint = "old", checkout = false)
        assertEquals("main", client.status(dir).branch)
        client.checkout(dir, "fix")
        assertEquals("demo\n", repos.read(dir, "README.md"))
    }

    @Test
    fun `invalid and duplicate names are refused`() {
        val dir = repos.repo()
        assertFailsWith<GitException> { client.createBranch(dir, "bad name") }
        assertFailsWith<GitException> { client.createBranch(dir, "a..b") }
        assertFailsWith<GitException> { client.createBranch(dir, "main") }
    }

    @Test
    fun `switching keeps local changes that do not collide and refuses those that would be lost`() {
        val dir = repos.repo()
        client.createBranch(dir, "other")
        repos.write(dir, "README.md", "other\n")
        client.commitAll(dir, "Other readme", repos.me)
        client.checkout(dir, "main")

        repos.write(dir, "src/main.c", "int main(void) { return 7; }\n")
        client.checkout(dir, "other")
        assertEquals("int main(void) { return 7; }\n", repos.read(dir, "src/main.c"), "carried over")

        client.checkout(dir, "main")
        repos.write(dir, "README.md", "mine, not committed\n")
        val error = assertFailsWith<GitException> { client.checkout(dir, "other") }
        assertTrue(error.message!!.contains("README.md"), error.message)
        assertEquals("mine, not committed\n", repos.read(dir, "README.md"))
        assertEquals("main", client.status(dir).branch)
    }

    @Test
    fun `rename and delete`() {
        val dir = repos.repo()
        client.createBranch(dir, "tmp", checkout = false)
        client.renameBranch(dir, "tmp", "scratch")
        assertEquals(listOf("main", "scratch"), client.branches(dir).map { it.name })
        client.deleteBranch(dir, "scratch")
        assertEquals(listOf("main"), client.branches(dir).map { it.name })
        assertFailsWith<GitException> { client.deleteBranch(dir, "main") }
    }

    @Test
    fun `an unmerged branch is only deleted when forced`() {
        val dir = repos.repo()
        client.createBranch(dir, "work")
        repos.write(dir, "work.c", "\n")
        client.commitAll(dir, "Work", repos.me)
        client.checkout(dir, "main")
        val error = assertFailsWith<GitException> { client.deleteBranch(dir, "work") }
        assertTrue(error.message!!.contains("not merged"), error.message)
        client.deleteBranch(dir, "work", force = true)
        assertEquals(listOf("main"), client.branches(dir).map { it.name })
    }

    @Test
    fun `merge fast forwards then merges then stops on conflicts`() {
        val dir = repos.repo()
        client.createBranch(dir, "ff")
        repos.write(dir, "ff.c", "\n")
        client.commitAll(dir, "FF", repos.me)
        client.checkout(dir, "main")
        assertEquals(MergeStatus.FAST_FORWARD, client.merge(dir, "ff", repos.me).status)
        assertEquals(MergeStatus.UP_TO_DATE, client.merge(dir, "ff", repos.me).status)

        client.createBranch(dir, "side")
        repos.write(dir, "side.c", "\n")
        client.commitAll(dir, "Side", repos.me)
        client.checkout(dir, "main")
        repos.write(dir, "main2.c", "\n")
        client.commitAll(dir, "Main", repos.me)
        assertEquals(MergeStatus.MERGED, client.merge(dir, "side", repos.me).status)
        val merge = client.log(dir).first()
        assertEquals("Merge branch 'side'", merge.message)
        assertEquals("Tester", merge.author)
        assertFalse(File(dir, ".git/config").readText().contains("Tester"), "identity stays out of the config")

        client.createBranch(dir, "clash")
        repos.write(dir, "README.md", "clash\n")
        client.commitAll(dir, "Clash", repos.me)
        client.checkout(dir, "main")
        repos.write(dir, "README.md", "main\n")
        client.commitAll(dir, "Main readme", repos.me)
        val outcome = client.merge(dir, "clash", repos.me)
        assertEquals(MergeOutcome(MergeStatus.CONFLICTS, listOf("README.md")), outcome)
        val status = client.status(dir)
        assertEquals(RepoState.MERGING, status.state)
        assertEquals(setOf("README.md"), status.conflicts)
        assertTrue(repos.read(dir, "README.md").contains("<<<<<<<"))

        // Resolve, mark resolved, commit.
        repos.write(dir, "README.md", "both\n")
        client.stage(dir, listOf("README.md"))
        client.commit(dir, "Merge clash", repos.me)
        assertEquals(RepoState.NORMAL, client.status(dir).state)
    }

    @Test
    fun `a real merge needs a clean tree but a fast forward does not`() {
        val dir = repos.repo()
        client.createBranch(dir, "side")
        repos.write(dir, "side.c", "\n")
        client.commitAll(dir, "Side", repos.me)
        client.checkout(dir, "main")
        repos.write(dir, "src/main.c", "dirty\n")
        assertEquals(MergeStatus.FAST_FORWARD, client.merge(dir, "side", repos.me).status)
        assertEquals("dirty\n", repos.read(dir, "src/main.c"))

        client.commitAll(dir, "Main", repos.me)
        client.checkout(dir, "side")
        repos.write(dir, "side2.c", "\n")
        client.commitAll(dir, "Side 2", repos.me)
        client.checkout(dir, "main")
        repos.write(dir, "README.md", "dirty\n")
        val error = assertFailsWith<GitException> { client.merge(dir, "side", repos.me) }
        assertTrue(error.message!!.contains("Commit or stash"), error.message)
    }

    @Test
    fun `a remote branch checks out as a local branch that follows it`() {
        val dir = repos.repo()
        val remote = repos.bare()
        client.setRemote(dir, "origin", remote)
        client.createBranch(dir, "topic")
        repos.write(dir, "topic.c", "\n")
        client.commitAll(dir, "Topic", repos.me)
        client.push(dir, null)
        client.checkout(dir, "main")
        client.deleteBranch(dir, "topic", force = true)

        val remoteBranch = client.branches(dir).single { it.name == "origin/topic" }
        assertTrue(remoteBranch.isRemote)
        client.checkout(dir, "origin/topic")
        val status = client.status(dir)
        assertEquals("topic", status.branch)
        assertEquals("origin/topic", status.upstream)
        assertNotNull(client.branches(dir).single { it.name == "topic" }.upstream)
    }
}
