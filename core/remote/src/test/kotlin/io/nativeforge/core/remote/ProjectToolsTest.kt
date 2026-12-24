package io.nativeforge.core.remote

import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.common.Outcome
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** Search, replace and git, as the browser asks for them. */
class ProjectToolsTest {
    private val dir = Files.createTempDirectory("nf-tools").toFile()
    private val backend = FakeBackend(dir)
    private val project: Project = runBlocking {
        val template = ProjectTemplates.all.first { it.id == "console" }
        (backend.createProject("tools", template, template.defaultOptions()) as Outcome.Success).value
    }
    private val files = ProjectFiles(project.root)
    private val search = SearchApi()
    private val git = GitApi(backend.git)

    private fun body(vararg pairs: Pair<String, Any?>) = Json.obj(*pairs)
    private fun write(path: String, text: String) = files.write(path, text.toByteArray())

    @Test
    fun `search finds saved and unsaved text`() {
        write("a.txt", "needle one\nx needle")
        write("b.txt", "nothing")
        val result = search.search(project, body("text" to "NEEDLE", "unsaved" to mapOf("b.txt" to "a needle not saved yet"))).toString()
        assertTrue("\"total\":3" in result && "b.txt" in result, result)
        assertTrue("\"total\":0" in search.search(project, body("text" to "NEEDLE", "matchCase" to true)).toString())
    }

    @Test
    fun `search refuses broken expressions and paths outside the project`() {
        assertFailsWith<IllegalArgumentException> { search.search(project, body("text" to "(", "regex" to true)) }
        assertFailsWith<FileAccessException> { search.search(project, body("text" to "x", "unsaved" to mapOf("../x" to "y"))) }
    }

    @Test
    fun `an expression that never ends is stopped`() {
        write("evil.txt", "a".repeat(200) + "!")
        val quick = SearchApi(deadlineMillis = 300)
        val query = body("text" to "(.*a){20}$", "regex" to true, "paths" to listOf("evil.txt"))
        assertEquals(408, assertFailsWith<FileAccessException> { quick.search(project, query) }.status)
        assertEquals(408, assertFailsWith<FileAccessException> { quick.replace(project, files, query) {} }.status)
    }

    @Test
    fun `replace writes only the files asked for`() {
        write("a.txt", "old old")
        write("b.txt", "old")
        val changed = mutableListOf<String>()
        val result = search.replace(project, files, body("text" to "old", "replacement" to "new", "paths" to listOf("a.txt")), changed::add).toString()
        assertTrue("\"total\":2" in result, result)
        assertEquals("new new", File(project.root, "a.txt").readText())
        assertEquals("old", File(project.root, "b.txt").readText())
        assertEquals(listOf("a.txt"), changed)
        assertFailsWith<FileAccessException> { search.replace(project, files, body("text" to "k", "paths" to listOf("../linked.json"))) {} }
    }

    @Test
    fun `git goes from no repository to a commit and a branch`() {
        assertTrue("\"repository\":false" in git.status(project).toString())
        git.run(project, body("op" to "init"))
        assertEquals("main", GitApi.branchOf(project.root))
        git.run(project, body("op" to "stage", "paths" to listOf(".")))
        assertFailsWith<IllegalArgumentException> { git.run(project, body("op" to "commit", "message" to "  ")) }
        git.run(project, body("op" to "commit", "message" to "First"))
        write("new.txt", "hello\n")
        val status = git.status(project).toString()
        assertTrue("new.txt" in status && "\"change\":\"U\"" in status, status)
        assertTrue("+hello" in git.diff(project, "new.txt", null).toString())
        assertTrue("First" in git.log(project, 0).toString())
        git.run(project, body("op" to "branch", "name" to "feature"))
        assertEquals("feature", GitApi.branchOf(project.root))
        git.run(project, body("op" to "discard", "paths" to listOf("new.txt")))
        assertFalse(File(project.root, "new.txt").exists())
    }

    @Test
    fun `git paths stay inside the project and pushing nowhere is an error, not a crash`() {
        git.run(project, body("op" to "init"))
        val secret = File(dir, "secret.txt").apply { writeText("keys") }
        for (op in listOf("stage", "discard")) {
            assertFailsWith<FileAccessException> { git.run(project, body("op" to op, "paths" to listOf("../../secret.txt"))) }
        }
        assertEquals("keys", secret.readText())
        assertFailsWith<FileAccessException> { git.run(project, body("op" to "push")) }
        assertFalse("keys" in runCatching { git.diff(project, "../../secret.txt", null).toString() }.getOrDefault(""))
        Files.createSymbolicLink(File(project.root, "link.txt").toPath(), secret.toPath())
        assertFalse("+keys" in runCatching { git.diff(project, "link.txt", null).toString() }.getOrDefault(""))
    }
}
