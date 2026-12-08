package io.nativeforge.core.remote

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import java.util.concurrent.atomic.AtomicInteger
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNull

class CodeIntelHubTest {
    private val dir: File = Files.createTempDirectory("nf-intel").toFile()
    private val fake = FakeBackend(dir)
    private val starts = AtomicInteger()

    /** Code intelligence on, counting every attempt to start clangd. */
    private val backend = object : RemoteBackend by fake {
        override fun codeIntelEnabled() = true
        override fun buildRequest(project: Project): BuildRequest = fake.buildRequest(project).also { starts.incrementAndGet() }
    }

    private fun project(): Project {
        val template = ProjectTemplates.all.first()
        val created = runBlocking { fake.createProject("demo", template, template.defaultOptions()) }
        return assertIs<Outcome.Success<Project>>(created).value
    }

    @Test
    fun `a stopped hub starts no clangd and refuses nothing with an exception`() {
        val project = project()
        val source = File(project.root, "src/main.c")
        val hub = CodeIntelHub(backend, SilentLogger) {}
        hub.stop()

        // Requests that arrive while the server shuts down: no clangd may start (it would be
        // left running with nobody to stop it), and nothing may throw.
        hub.sync(project, source, "int x;")
        assertNull(hub.completion(project, source, "int x;", 0, 0))
        assertNull(hub.hover(project, source, "int x;", 0, 0))
        hub.refreshDatabase(project)
        Thread.sleep(200)
        assertEquals(0, starts.get())
    }
}
