package io.nativeforge.core.project

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.model.Project
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** A clone that cannot become a project must not stay as an unlisted folder that blocks its name. */
class ImportRecoveryTest {
    private val appFiles: File = Files.createTempDirectory("nf-import").toFile()
    private val workspace = File(appFiles, "projects").apply { mkdirs() }
    private val trust = ProjectTrust(File(appFiles, "untrusted-projects.json"))
    private val repository = FileSystemProjectRepository(workspaceRoot = workspace, trust = trust)

    @AfterTest
    fun cleanUp() {
        appFiles.deleteRecursively()
    }

    private fun folder(name: String, git: Boolean = true) = File(workspace, name).apply {
        mkdirs()
        if (git) File(this, ".git").mkdirs()
        File(this, "main.c").writeText("int main(void) { return 0; }\n")
    }

    /** A folder in the place of `nativeforge.json`, so the configuration cannot be written. */
    private fun File.blockConfig() = apply { File(this, "nativeforge.json/x").mkdirs() }

    @Test
    fun `a new folder that cannot be imported is deleted and its name is free again`() = runBlocking<Unit> {
        val clone = folder("clone").blockConfig()
        assertIs<Outcome.Failure>(repository.importNewDirectory(clone))
        assertFalse(clone.exists())
        assertIs<Outcome.Success<File>>(repository.directoryFor("clone"))
    }

    @Test
    fun `a new folder that is imported is kept`() = runBlocking<Unit> {
        val clone = folder("clone")
        assertIs<Outcome.Success<Project>>(repository.importNewDirectory(clone))
        assertEquals(listOf("clone"), repository.listProjects().map { it.name })
    }

    @Test
    fun `a folder outside the workspace is refused and never deleted`() = runBlocking<Unit> {
        val outside = File(appFiles, "outside").apply { mkdirs() }
        assertIs<Outcome.Failure>(repository.importNewDirectory(outside))
        assertTrue(outside.isDirectory)
    }

    @Test
    fun `importing an existing folder never deletes it`() = runBlocking<Unit> {
        val existing = folder("mine").blockConfig()
        assertIs<Outcome.Failure>(repository.importDirectory(existing))
        assertTrue(File(existing, "main.c").isFile)
    }

    @Test
    fun `a clone left behind by a failed import is listed again and stays untrusted`() = runBlocking<Unit> {
        val left = folder("Cpp-Template").also(trust::markUntrusted)
        assertEquals(listOf("Cpp-Template"), repository.recoverImports().map { it.name })
        assertEquals(listOf("Cpp-Template"), repository.listProjects().map { it.name })
        assertFalse(trust.isTrusted(left))
        assertEquals(emptyList(), repository.recoverImports())
    }

    @Test
    fun `only finished clones are recovered`() = runBlocking<Unit> {
        folder("still-cloning")
        folder("half-a-copy", git = false).also(trust::markUntrusted)
        assertEquals(emptyList(), repository.recoverImports())
        assertEquals(emptyList(), repository.listProjects())
    }
}
