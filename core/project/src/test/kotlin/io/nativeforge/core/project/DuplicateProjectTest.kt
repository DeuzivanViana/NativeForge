package io.nativeforge.core.project

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

class DuplicateProjectTest {

    private val workspace: File = Files.createTempDirectory("nf-workspace").toFile()
    private val trustFile = File(Files.createTempDirectory("nf-trust").toFile(), "untrusted.json")
    private val trust = ProjectTrust(trustFile)
    private val repository = FileSystemProjectRepository(workspace, trust = trust)

    private fun created(name: String) = runBlocking { repository.create(name, ProjectTemplates.all.first()).getOrNull()!! }

    @Test
    fun `copies the sources under the new name, without build output or git`() = runBlocking<Unit> {
        val original = created("Demo")
        File(original.root, "assets/level.txt").apply { parentFile.mkdirs(); writeText("1") }
        File(original.root, "build/debug/main").apply { parentFile.mkdirs(); writeText("binary") }
        File(original.root, ".git/HEAD").apply { parentFile.mkdirs(); writeText("ref: refs/heads/main") }

        val copy = assertIs<Outcome.Success<*>>(repository.duplicate(original, "Demo copy")).value as io.nativeforge.core.project.model.Project

        assertEquals("Demo copy", copy.config.name)
        assertEquals(File(workspace, "Demo copy"), copy.root)
        assertEquals("1", File(copy.root, "assets/level.txt").readText())
        assertFalse(File(copy.root, "build").exists())
        assertFalse(File(copy.root, ".git").exists())
        assertEquals("Demo copy", repository.open("Demo copy").getOrNull()!!.config.name)
        // The original is untouched.
        assertEquals("Demo", repository.open("Demo").getOrNull()!!.config.name)
    }

    @Test
    fun `a copy of an untrusted project is untrusted too`() = runBlocking<Unit> {
        val original = created("Cloned")
        trust.markUntrusted(original.root)
        val copy = repository.duplicate(original, "Cloned copy").getOrNull()!!
        assertFalse(trust.isTrusted(copy.root))

        val mine = created("Mine")
        assertTrue(trust.isTrusted(repository.duplicate(mine, "Mine copy").getOrNull()!!.root))
    }

    @Test
    fun `names are validated and never overwrite a project`() = runBlocking<Unit> {
        val original = created("A")
        created("B")
        assertIs<Outcome.Failure>(repository.duplicate(original, "B"))
        assertIs<Outcome.Failure>(repository.duplicate(original, "../escape"))
        assertFalse(File(workspace.parentFile, "escape").exists())
    }

    @Test
    fun `suggested names do not collide`() {
        val original = created("Game")
        assertEquals("Game copy", repository.copyName(original))
        created("Game copy")
        assertEquals("Game copy 2", repository.copyName(original))
    }
}
