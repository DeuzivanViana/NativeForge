package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.NativeDependency
import java.io.File
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals

/** The project's number of compile jobs reaches every build tool. */
class BuildJobsTest {
    private val root: File = Files.createTempDirectory("nf-jobs").toFile()
    private val toolchain = FakeToolchain(File(root, "toolchain"))
    private val meson = NativeDependency("meson", tools = mapOf("meson" to touch("pkgs/meson.py")))

    init {
        listOf(toolchain.make, toolchain.python).forEach { it.parentFile.mkdirs(); it.writeText("") }
        listOf("src/main.c", "CMakeLists.txt", "Makefile", "build.ninja", "meson.build").forEach { touch("app/$it") }
    }

    @AfterTest fun cleanUp() {
        root.deleteRecursively()
    }

    private fun touch(path: String) = File(root, path).apply { parentFile.mkdirs(); writeText("") }

    private fun request(kind: BuildSystemKind, jobs: Int?) =
        BuildRequest(Project(File(root, "app"), ProjectConfig(name = "app", buildSystem = kind, buildJobs = jobs)), toolchain, dependencies = listOf(meson))

    private fun plan(kind: BuildSystemKind, jobs: Int?): BuildPlan = BuildSystemRegistry.default().get(kind).plan(request(kind, jobs))

    private fun List<String>.after(option: String) = this[indexOf(option) + 1]

    /** The jobs each build system runs with when the project asks for [jobs]. */
    private fun jobsUsed(jobs: Int?): Map<BuildSystemKind, Int> = BuildSystemKind.entries.associateWith { kind ->
        val plan = plan(kind, jobs)
        val command = plan.steps.last().process.command
        when (kind) {
            BuildSystemKind.SINGLE -> plan.parallelJobs
            BuildSystemKind.CMAKE -> command.after("--parallel").toInt()
            BuildSystemKind.MAKE -> command.single { it.startsWith("-j") }.removePrefix("-j").toInt()
            BuildSystemKind.NINJA, BuildSystemKind.MESON -> command.after("-j").toInt()
        }
    }

    private fun everywhere(jobs: Int) = BuildSystemKind.entries.associateWith { jobs }

    @Test
    fun `without a number the toolchain chooses`() = assertEquals(everywhere(toolchain.parallelJobs), jobsUsed(null))

    @Test
    fun `the project's number wins`() {
        assertEquals(everywhere(1), jobsUsed(1))
        assertEquals(everywhere(6), jobsUsed(6))
    }

    @Test
    fun `there are never more jobs than cores`() = assertEquals(everywhere(toolchain.cores), jobsUsed(64))

    @Test
    fun `tests run with the same number`() {
        val dir = File(root, "app/build")
        assertEquals("6", ProgramTargets.testCommand(request(BuildSystemKind.CMAKE, 6), dir)!!.after("--parallel"))
        assertEquals("6", ProgramTargets.testCommand(request(BuildSystemKind.MESON, 6), dir)!!.after("--num-processes"))
    }
}
