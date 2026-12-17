package io.nativeforge.core.usecases

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessEvent
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.toolchain.Toolchain
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.test.runTest
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

class CheckExamplesUseCaseTest {
    private val root: File = Files.createTempDirectory("nf-examples").toFile()
    private val repository = FileSystemProjectRepository(File(root, "projects"))
    private val console = ProjectTemplates.all.first { it.id == "console" }

    @Test
    fun `every language and build system of a template is a case`() {
        val cases = CheckExamplesUseCase.cases(ProjectTemplates.all, ids = listOf("console"))
        assertEquals(console.languages.size * console.buildSystems.size, cases.size)
        assertTrue(ExampleCase(console, Language.C, BuildSystemKind.MESON) in cases)
        assertEquals("console-c-meson", ExampleCase(console, Language.C, BuildSystemKind.MESON).name)
        assertEquals(ProjectTemplates.all.sumOf { it.languages.size * it.buildSystems.size }, CheckExamplesUseCase.cases(ProjectTemplates.all).size)
    }

    @Test
    fun `shards split the cases without overlap`() {
        val cases = CheckExamplesUseCase.cases(ProjectTemplates.all)
        val shards = (0 until 3).map { CheckExamplesUseCase.shard(cases, it, 3) }
        assertEquals(cases.toSet(), shards.flatten().toSet())
        assertEquals(cases.size, shards.sumOf { it.size })
    }

    @Test
    fun `an example is created with its language and build system, built and started`() = runTest {
        val builds = FakeBuilds(program = File(root, "program"))
        var started: Pair<Project, BuildArtifact>? = null
        val check = CheckExamplesUseCase(repository, BuildProjectUseCase(FakePackages(), TestToolchain(root), builds::run), { _, project, artifact ->
            started = project to artifact
            RunCheck.Passed("exit 0")
        })

        val result = check.check(ExampleCase(console, Language.C, BuildSystemKind.CMAKE))

        assertTrue(result.built)
        assertEquals(RunCheck.Passed("exit 0"), result.run)
        val config = builds.requests.single().project.config
        assertEquals(BuildSystemKind.CMAKE, config.buildSystem)
        assertEquals(Language.C, config.language)
        assertEquals(File(root, "program"), started?.second?.file)
    }

    @Test
    fun `a failed build keeps its last output and starts nothing`() = runTest {
        var started = false
        val check = CheckExamplesUseCase(repository, BuildProjectUseCase(FakePackages(), TestToolchain(root), FakeBuilds()::run), { _, _, _ ->
            started = true
            RunCheck.Passed("")
        })

        val result = check.check(ExampleCase(console, Language.CPP, BuildSystemKind.MESON))

        assertFalse(result.built)
        assertFalse(started)
        assertTrue("compiling" in result.log, result.log.toString())
    }

    // ExampleRunCheck

    private val python = File(root, "bin/python3")
    private val toolchain = object : Toolchain by TestToolchain(root) {
        override fun programEnvironment(needed: Collection<String>) = mapOf("NEEDED" to needed.joinToString())
    }
    private val project = Project(File(root, "p").apply { mkdirs() }, ProjectConfig(name = "p"))
    private val specs = mutableListOf<ProcessSpec>()

    private fun runner(vararg events: ProcessEvent) = ProcessRunner { spec -> specs += spec; flowOf(*events) }

    private fun runCheck(processes: ProcessRunner) =
        ExampleRunCheck(toolchain, processes, timeoutMillis = 1_000, needed = { listOf("libandroid.so") })

    private val program = BuildArtifact(File(root, "main"), ArtifactKind.EXECUTABLE, emptyList())
    private fun case(id: String) = ExampleCase(ProjectTemplates.all.first { it.id == id }, Language.C, BuildSystemKind.SINGLE)

    @Test
    fun `a console example runs with the environment for built programs`() = runTest {
        val result = runCheck(runner(ProcessEvent.Exited(0))).check(case("console"), project, program)
        assertEquals(RunCheck.Passed("exit 0"), result)
        assertEquals(listOf(program.file.path), specs.single().command)
        assertEquals("libandroid.so", specs.single().environment["NEEDED"])
    }

    @Test
    fun `a console example that stops with an error fails with its output`() = runTest {
        val result = runCheck(runner(ProcessEvent.Output(OutputStream.STDERR, "CANNOT LINK EXECUTABLE"), ProcessEvent.Exited(1)))
            .check(case("console"), project, program)
        assertIs<RunCheck.Failed>(result)
        assertTrue("CANNOT LINK EXECUTABLE" in result.detail, result.detail)
    }

    @Test
    fun `a console example still running at the timeout has started`() = runTest {
        val forever = ProcessRunner { flow<ProcessEvent> { awaitCancellation() } }
        assertIs<RunCheck.Passed>(runCheck(forever).check(case("console"), project, program))
    }

    @Test
    fun `a full-screen terminal example is not started`() = runTest {
        assertIs<RunCheck.Skipped>(runCheck(runner(ProcessEvent.Exited(0))).check(case("ncurses-tui"), project, program))
        assertTrue(specs.isEmpty())
    }

    @Test
    fun `a graphical example is loaded after its runtime libraries`() = runTest {
        python.apply { parentFile.mkdirs(); writeText("") }
        val library = BuildArtifact(File(root, "libmain.so"), ArtifactKind.SHARED_LIBRARY, listOf(File(root, "libSDL3.so")))
        val result = runCheck(runner(ProcessEvent.Exited(0))).check(case("sdl3"), project, library)
        assertEquals(RunCheck.Passed("loaded"), result)
        val command = specs.single().command
        assertEquals(python.path, command.first())
        assertEquals(listOf(File(root, "libSDL3.so").path, File(root, "libmain.so").path), command.takeLast(2))
        assertEquals("libandroid.so", specs.single().environment["NEEDED"])
    }

    @Test
    fun `a graphical example is not loaded without python`() = runTest {
        val library = BuildArtifact(File(root, "libmain.so"), ArtifactKind.SHARED_LIBRARY, emptyList())
        assertIs<RunCheck.Skipped>(runCheck(runner(ProcessEvent.Exited(0))).check(case("raylib"), project, library))
    }
}
