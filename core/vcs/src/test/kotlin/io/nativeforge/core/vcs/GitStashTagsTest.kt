package io.nativeforge.core.vcs

import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class GitStashTagsTest {

    private val repos = GitTestRepos()
    private val client = repos.client

    @Test
    fun `stash puts changes aside, new files included, and pop brings them back`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "work in progress\n")
        repos.write(dir, "draft.c", "\n")

        assertTrue(client.stash(dir, "half done", repos.me))
        assertFalse(client.status(dir).hasChanges)
        assertFalse(File(dir, "draft.c").exists())
        val stashes = client.stashes(dir)
        assertEquals(1, stashes.size)
        assertEquals(0, stashes[0].index)
        assertTrue(stashes[0].message.contains("half done"), stashes[0].message)

        client.applyStash(dir, 0, drop = true)
        assertEquals("work in progress\n", repos.read(dir, "README.md"))
        assertTrue(File(dir, "draft.c").exists())
        assertTrue(client.stashes(dir).isEmpty())
    }

    @Test
    fun `stash with nothing to save says so`() {
        val dir = repos.repo()
        assertFalse(client.stash(dir, "", repos.me))
    }

    @Test
    fun `apply keeps the stash and drop removes the right one`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "first\n")
        client.stash(dir, "first", repos.me)
        repos.write(dir, "README.md", "second\n")
        client.stash(dir, "second", repos.me)
        assertEquals(listOf(0, 1), client.stashes(dir).map { it.index })
        assertTrue(client.stashes(dir)[0].message.contains("second"))

        client.applyStash(dir, 1, drop = false)
        assertEquals("first\n", repos.read(dir, "README.md"))
        assertEquals(2, client.stashes(dir).size)

        client.dropStash(dir, 0)
        assertTrue(client.stashes(dir).single().message.contains("first"))
    }

    @Test
    fun `applying a stash over conflicting changes fails without touching them`() {
        val dir = repos.repo()
        repos.write(dir, "README.md", "stashed\n")
        client.stash(dir, "s", repos.me)
        repos.write(dir, "README.md", "local\n")
        assertFailsWith<GitException> { client.applyStash(dir, 0, drop = true) }
        assertEquals("local\n", repos.read(dir, "README.md"))
        assertEquals(1, client.stashes(dir).size)
    }

    @Test
    fun `tags`() {
        val dir = repos.repo()
        client.createTag(dir, "v1.0.0", "", repos.me)
        client.createTag(dir, "v1.0.1", "Release 1.0.1", repos.me)
        val head = client.log(dir).first().shortId
        val tags = client.tags(dir)
        assertEquals(listOf("v1.0.0", "v1.0.1"), tags.map { it.name })
        assertNull(tags[0].message)
        assertEquals("Release 1.0.1", tags[1].message)
        assertTrue(tags.all { it.target == head })
        assertFailsWith<GitException> { client.createTag(dir, "v1.0.0", "", repos.me) }
        assertFailsWith<GitException> { client.createTag(dir, "bad tag", "", repos.me) }
        client.deleteTag(dir, "v1.0.0")
        assertEquals(listOf("v1.0.1"), client.tags(dir).map { it.name })
    }

    @Test
    fun `tags are pushed on request`() {
        val remote = repos.bare()
        val dir = repos.repo()
        client.setRemote(dir, "origin", remote)
        client.createTag(dir, "v2", "", repos.me)
        client.push(dir, null, pushTags = true)
        val copy = File(repos.root, "copy")
        client.cloneFrom(remote, copy, null, null, {}, { false })
        assertEquals(listOf("v2"), client.tags(copy).map { it.name })
    }
}
