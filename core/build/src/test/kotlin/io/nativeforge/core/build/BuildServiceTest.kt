package io.nativeforge.core.build

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.BuildSystem
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessEvent
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.Toolchain
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.test.runTest
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.util.concurrent.Executors
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertSame
import kotlin.test.assertTrue

/** The paths of [BuildService.build] before any step runs. */
class BuildServiceTest {
    private val root: File = Files.createTempDirectory("nf-build-service").toFile()
    private val program = File(root, "program").apply { writeText("") }

    private val ioExecutor = Executors.newSingleThreadExecutor { Thread(it, IO_THREAD) }
    private val io = ioExecutor.asCoroutineDispatcher()
    private val dispatchers = object : DispatcherProvider {
        override val io = this@BuildServiceTest.io
        override val default = this@BuildServiceTest.io
    }

    @AfterTest
    fun tearDown() {
        io.close()
        root.deleteRecursively()
    }

    private val started = mutableListOf<List<String>>()
    private val runner = ProcessRunner { spec -> emptyFlow<ProcessEvent>().also { started += spec.command } }

    /** A build system with nothing to do, recording the thread it plans on. */
    private class UpToDate(private val program: File) : BuildSystem {
        override val kind = BuildSystemKind.SINGLE
        var planThread: Thread? = null
        override fun plan(request: BuildRequest): BuildPlan {
            planThread = Thread.currentThread()
            return BuildPlan(emptyList(), BuildArtifact(program, ArtifactKind.EXECUTABLE, emptyList()))
        }
    }

    /** [FakeToolchain] whose [prepare] runs [onPrepare] and that may lack components. */
    private fun toolchain(missing: List<String> = emptyList(), onPrepare: () -> Unit = {}): Toolchain =
        object : Toolchain by FakeToolchain(root) {
            override fun prepare() = onPrepare()
            override fun missingComponents() = missing
        }

    private fun project(kind: BuildSystemKind = BuildSystemKind.SINGLE) =
        Project(root, ProjectConfig(name = "demo", buildSystem = kind))

    @Test
    fun `preparing and planning run on the injected IO dispatcher`() = runBlocking {
        val system = UpToDate(program)
        var prepareThread: Thread? = null
        // The thread's name gets a coroutine suffix in debug mode, so threads are compared.
        val ioThread = ioExecutor.submit<Thread> { Thread.currentThread() }.get()
        val service = BuildService(BuildSystemRegistry(listOf(system)), BuildExecutor(runner), dispatchers = dispatchers)

        val events = service.build(BuildRequest(project(), toolchain { prepareThread = Thread.currentThread() })).toList()

        assertTrue(Thread.currentThread() !== ioThread, "the collector is elsewhere")
        assertSame(ioThread, prepareThread)
        assertSame(ioThread, system.planThread)
        // Same events, same order as before.
        assertEquals(2, events.size, events.toString())
        assertEquals(BuildEvent.Output(OutputStream.STDOUT, "Everything is up to date."), events[0])
        assertTrue(assertIs<BuildEvent.Finished>(events[1]).result.success)
    }

    @Test
    fun `a toolchain that fails to prepare is reported and the build goes on`() = runTest {
        val system = UpToDate(program)
        val service = BuildService(BuildSystemRegistry(listOf(system)), BuildExecutor(runner))

        val events = service.build(BuildRequest(project(), toolchain { throw IOException("Read-only file system") })).toList()

        val warning = assertIs<BuildEvent.Output>(events.first())
        assertEquals(OutputStream.STDERR, warning.stream)
        assertTrue("could not prepare the toolchain" in warning.line && "Read-only file system" in warning.line, warning.line)
        assertTrue(system.planThread != null, "planning still happened")
        assertTrue(assertIs<BuildEvent.Finished>(events.last()).result.success)
    }

    @Test
    fun `a missing toolchain stops before preparing or planning`() = runTest {
        val system = UpToDate(program)
        var prepared = false
        val service = BuildService(BuildSystemRegistry(listOf(system)), BuildExecutor(runner))

        val events = service.build(BuildRequest(project(), toolchain(missing = listOf("clang")) { prepared = true })).toList()

        assertFalse(prepared)
        assertEquals(null, system.planThread)
        assertEquals(2, events.size, events.toString())
        val error = assertIs<BuildEvent.Output>(events[0])
        assertEquals(OutputStream.STDERR, error.stream)
        assertTrue("missing: clang" in error.line, error.line)
        assertFalse(assertIs<BuildEvent.Finished>(events[1]).result.success)
    }

    @Test
    fun `a project without sources fails with the planner's message and runs nothing`() = runTest {
        File(root, "src").mkdirs()
        val service = BuildService(BuildSystemRegistry.default(), BuildExecutor(runner))

        val events = service.build(BuildRequest(project(), FakeToolchain(root))).toList()

        assertTrue(started.isEmpty(), "no process was started: $started")
        val error = events.filterIsInstance<BuildEvent.Output>().single { it.stream == OutputStream.STDERR }
        assertTrue("No C/C++ source files found" in error.line, error.line)
        val finished = assertIs<BuildEvent.Finished>(events.last())
        assertFalse(finished.result.success)
        assertEquals(1, events.count { it is BuildEvent.Finished })
    }

    @Test
    fun `a build system that is not registered fails cleanly`() = runTest {
        val service = BuildService(BuildSystemRegistry(listOf(UpToDate(program))), BuildExecutor(runner))

        val events = service.build(BuildRequest(project(BuildSystemKind.NINJA), FakeToolchain(root))).toList()

        val error = assertIs<BuildEvent.Output>(events.single { it is BuildEvent.Output })
        assertTrue("No build system registered for NINJA" in error.line, error.line)
        assertFalse(assertIs<BuildEvent.Finished>(events.last()).result.success)
    }

    private companion object {
        const val IO_THREAD = "nf-test-io"
    }
}
