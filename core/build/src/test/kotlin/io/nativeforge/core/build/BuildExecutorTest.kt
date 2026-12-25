package io.nativeforge.core.build

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.ArtifactResolution
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.common.process.ProcessEvent
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.process.ProcessSpec
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.launch
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runTest
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.util.concurrent.atomic.AtomicInteger
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

class BuildExecutorTest {

    private val root: File = Files.createTempDirectory("nf-exec").toFile()
    private val artifact = File(root, "program").apply { writeText("") }

    /** Every command is `name [exit code]`; it prints two lines, takes 100 ms and records how many run at once. */
    private class FakeRunner : ProcessRunner {
        val running = AtomicInteger()
        val mostAtOnce = AtomicInteger()
        val started = mutableListOf<String>()

        override fun run(spec: ProcessSpec) = flow {
            val name = spec.command[0]
            synchronized(started) { started += name }
            mostAtOnce.accumulateAndGet(running.incrementAndGet()) { a, b -> maxOf(a, b) }
            emit(ProcessEvent.Output(OutputStream.STDERR, "$name: first line"))
            delay(100)
            emit(ProcessEvent.Output(OutputStream.STDERR, "$name: second line"))
            running.decrementAndGet()
            emit(ProcessEvent.Exited(spec.command.getOrNull(1)?.toInt() ?: 0))
        }
    }

    private fun step(name: String, parallel: Boolean, exitCode: Int = 0) =
        BuildStep(name, ProcessSpec(listOf(name, exitCode.toString()), root), parallel)

    private fun plan(steps: List<BuildStep>, jobs: Int) =
        BuildPlan(steps, BuildArtifact(artifact, ArtifactKind.EXECUTABLE, emptyList()), parallelJobs = jobs)

    @Test
    fun `compile steps run together and the link waits for them`() = runTest {
        val runner = FakeRunner()
        val steps = (1..5).map { step("cc$it", parallel = true) } + step("link", parallel = false)
        val events = BuildExecutor(runner).execute(plan(steps, jobs = 3)).toList()

        assertEquals(3, runner.mostAtOnce.get(), "no more than parallelJobs at once")
        assertEquals("link", runner.started.last())
        val result = (events.last() as BuildEvent.Finished).result
        assertTrue(result.success)
        // Each step's lines stay together, right after its "started" event.
        val lines = events.filterIsInstance<BuildEvent.Output>().map { it.line }
        for (name in steps.map { it.description }) {
            val first = lines.indexOf("$name: first line")
            assertEquals("$name: second line", lines[first + 1])
        }
        val indices = events.filterIsInstance<BuildEvent.StepStarted>().map { it.index }.sorted()
        assertEquals((0..5).toList(), indices)
        // The first compiles are announced when they start, before any of them has ended.
        assertTrue(events.first() is BuildEvent.StepLaunched)
        assertEquals(5, events.count { it is BuildEvent.StepLaunched }, "the link is a step alone: its StepStarted is enough")
    }

    @Test
    fun `a failed compile stops the build before the link`() = runTest {
        val runner = FakeRunner()
        val steps = listOf(step("cc1", true), step("cc2", true, exitCode = 1), step("cc3", true), step("cc4", true)) +
            step("link", parallel = false)
        val events = BuildExecutor(runner).execute(plan(steps, jobs = 2)).toList()

        assertFalse("link" in runner.started)
        assertFalse("cc3" in runner.started || "cc4" in runner.started, "nothing new starts after a failure")
        assertFalse((events.last() as BuildEvent.Finished).result.success)
        assertTrue(events.any { it is BuildEvent.StepFinished && it.exitCode == 1 })
    }

    @Test
    fun `a tool killed by the system is explained, an ordinary failure is not`() = runTest {
        suspend fun lines(exitCode: Int) = BuildExecutor(FakeRunner())
            .execute(plan(listOf(step("/usr/bin/ccache", parallel = false, exitCode)), jobs = 1)).toList()
            .filterIsInstance<BuildEvent.Output>().map { it.line }

        assertTrue(lines(132).any { it.startsWith("ccache was stopped by the system: illegal instruction") })
        assertTrue(lines(1).none { "stopped by the system" in it })
        assertTrue(lines(128).none { "stopped by the system" in it })
    }

    @Test
    fun `one job runs the steps one after another`() = runTest {
        val runner = FakeRunner()
        val steps = (1..3).map { step("cc$it", parallel = true) }
        BuildExecutor(runner).execute(plan(steps, jobs = 1)).toList()
        assertEquals(1, runner.mostAtOnce.get())
        assertEquals(listOf("cc1", "cc2", "cc3"), runner.started)
    }

    @Test
    fun `a program path that names a folder is not taken for the program`() = runTest {
        // A CMake project without a target used to name its build folder as the program: the
        // build "succeeded" with a folder to run. The newest program in the folder is used instead.
        val buildDir = File(root, "cmake-build").apply { mkdirs() }
        val program = File(buildDir, "app").apply { writeBytes(TestElf.build().also { it[16] = 2 }) }
        val plan = BuildPlan(
            listOf(step("cmake", parallel = false)),
            BuildArtifact(buildDir, ArtifactKind.EXECUTABLE, emptyList()),
            artifactSearchRoot = buildDir,
        )
        val result = (BuildExecutor(FakeRunner()).execute(plan).toList().last() as BuildEvent.Finished).result
        assertTrue(result.success)
        assertEquals(program, result.artifact?.file)
    }

    /** Like [FakeRunner], but programs named in [missing] cannot start, as when clang is not installed. */
    private class MissingProgramRunner(private val missing: Set<String>) : ProcessRunner {
        val inner = FakeRunner()
        override fun run(spec: ProcessSpec) =
            if (spec.command[0] in missing) {
                flow<ProcessEvent> { throw IOException("Cannot run program \"${spec.command[0]}\": error=2, No such file or directory") }
            } else {
                inner.run(spec)
            }
    }

    @Test
    fun `a step whose program cannot start fails the build instead of throwing`() = runTest {
        val runner = MissingProgramRunner(setOf("cc2"))
        val steps = listOf(step("cc1", false), step("cc2", false), step("link", false))
        val events = BuildExecutor(runner).execute(plan(steps, jobs = 1)).toList()

        assertFalse("link" in runner.inner.started, "nothing runs after the failed step")
        val error = events.filterIsInstance<BuildEvent.Output>().single { it.line.startsWith("Could not start") }
        assertEquals(OutputStream.STDERR, error.stream)
        assertTrue("cc2" in error.line && "No such file or directory" in error.line, error.line)
        val finishedSteps = events.filterIsInstance<BuildEvent.StepFinished>()
        assertEquals(listOf("cc1" to 0, "cc2" to -1), finishedSteps.map { it.step.description to it.exitCode })
        // The line comes between the step's start and its end.
        val started = events.indexOfFirst { it is BuildEvent.StepStarted && it.step.description == "cc2" }
        assertTrue(started < events.indexOf(error) && events.indexOf(error) < events.indexOf(finishedSteps.last()))
        val finished = assertIs<BuildEvent.Finished>(events.last())
        assertFalse(finished.result.success)
        assertTrue(finished.result.diagnostics.isEmpty(), "the line is not taken for a compiler diagnostic")
    }

    @Test
    fun `a parallel step whose program cannot start fails the build`() = runTest {
        val runner = MissingProgramRunner(setOf("cc2"))
        val steps = (1..3).map { step("cc$it", parallel = true) } + step("link", parallel = false)
        val events = BuildExecutor(runner).execute(plan(steps, jobs = 3)).toList()

        assertFalse("link" in runner.inner.started)
        assertTrue(events.any { it is BuildEvent.Output && it.stream == OutputStream.STDERR && it.line.startsWith("Could not start cc2") })
        assertTrue(events.any { it is BuildEvent.StepFinished && it.step.description == "cc2" && it.exitCode == -1 })
        assertFalse(assertIs<BuildEvent.Finished>(events.last()).result.success)
    }

    @Test
    fun `a missing program on the real process runner ends with a failed build`() = runTest {
        val missing = File(root, "no-such-compiler").path
        val plan = plan(listOf(BuildStep("compile", ProcessSpec(listOf(missing, "-c", "main.c"), root))), jobs = 1)
        val events = BuildExecutor(JvmProcessRunner()).execute(plan).toList()

        assertTrue(events.any { it is BuildEvent.Output && it.line.startsWith("Could not start $missing") }, events.toString())
        assertTrue(events.any { it is BuildEvent.StepFinished && it.exitCode == -1 })
        assertFalse(assertIs<BuildEvent.Finished>(events.last()).result.success)
    }

    @Test
    fun `cancelling a build still cancels it and reports no result`() = runTest {
        val hanging = ProcessRunner { flow { awaitCancellation() } }
        val events = mutableListOf<BuildEvent>()
        val job = launch { BuildExecutor(hanging).execute(plan(listOf(step("cc1", false)), jobs = 1)).collect { events += it } }
        advanceTimeBy(1_000)
        job.cancel()
        job.join()

        assertTrue(job.isCancelled)
        assertTrue(events.none { it is BuildEvent.Finished || it is BuildEvent.StepFinished }, events.toString())
        assertTrue(events.none { it is BuildEvent.Output }, "no error line for a cancelled step")
    }

    @Test
    fun `a resolved program replaces the planned one and its note is shown`() = runTest {
        val chosen = File(root, "app/demo").apply { parentFile.mkdirs(); writeText("") }
        val plan = plan(listOf(step("cmake", parallel = false)), jobs = 1)
            .copy(resolveArtifact = { ArtifactResolution.Found(chosen, "Programs: demo, demo_tests (test).") })
        val events = BuildExecutor(FakeRunner()).execute(plan).toList()
        val result = (events.last() as BuildEvent.Finished).result
        assertEquals(chosen, result.artifact?.file)
        assertTrue(events.any { it is BuildEvent.Output && it.line == "Programs: demo, demo_tests (test)." })
    }

    @Test
    fun `a failed resolution fails the build with its message`() = runTest {
        val plan = plan(listOf(step("cmake", parallel = false)), jobs = 1)
            .copy(resolveArtifact = { ArtifactResolution.Failed("No CMake target 'server'.") })
        val events = BuildExecutor(FakeRunner()).execute(plan).toList()
        assertFalse((events.last() as BuildEvent.Finished).result.success)
        assertTrue(events.any { it is BuildEvent.Output && it.stream == OutputStream.STDERR && it.line == "No CMake target 'server'." })
    }

    @Test
    fun `a resolved program that the build did not write fails the build`() = runTest {
        val plan = plan(listOf(step("cmake", parallel = false)), jobs = 1)
            .copy(resolveArtifact = { ArtifactResolution.Found(File(root, "missing/app"), null) })
        val result = (BuildExecutor(FakeRunner()).execute(plan).toList().last() as BuildEvent.Finished).result
        assertFalse(result.success)
    }

    @Test
    fun `a build that needs no program succeeds without one`() = runTest {
        val plan = BuildPlan(
            listOf(step("cmake", parallel = false)),
            BuildArtifact(File(root, "nothing"), ArtifactKind.EXECUTABLE, emptyList()),
            requiresArtifact = false,
        )
        val result = (BuildExecutor(FakeRunner()).execute(plan).toList().last() as BuildEvent.Finished).result
        assertTrue(result.success)
        assertEquals(null, result.artifact)
    }

    @Test
    fun `colored output keeps its colors for the log and is parsed as plain text`() = runTest {
        val esc = "\u001b"
        val raw = "${esc}[1mmain.c:3:5: ${esc}[0m${esc}[0;1;31merror: ${esc}[0m${esc}[1mexpected ';'${esc}[0m"
        val runner = ProcessRunner {
            flow {
                emit(ProcessEvent.Output(OutputStream.STDERR, raw))
                emit(ProcessEvent.Exited(1))
            }
        }
        val events = BuildExecutor(runner).execute(plan(listOf(step("clang", parallel = false)), jobs = 1)).toList()
        val output = events.filterIsInstance<BuildEvent.Output>().single()
        assertEquals("main.c:3:5: error: expected ';'", output.line)
        assertEquals(raw, output.styled)
        val diagnostic = events.filterIsInstance<BuildEvent.DiagnosticReported>().single().diagnostic
        assertEquals("main.c", diagnostic.file)
        assertEquals(3, diagnostic.line)
        assertEquals("expected ';'", diagnostic.message)
    }

    @Test
    fun `plain output has the same text in both forms`() {
        val event = BuildEvent.Output(OutputStream.STDOUT, "hello")
        assertEquals("hello", event.styled)
    }
}
