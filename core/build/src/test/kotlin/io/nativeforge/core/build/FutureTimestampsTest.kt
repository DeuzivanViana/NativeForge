package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.runTest
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** Files extracted from an archive made in another time zone can be dated hours ahead. */
class FutureTimestampsTest {
    private val root: File = Files.createTempDirectory("nf-future").toFile()
    private val now = 1_800_000_000_000L
    private val threeHours = 3 * 3600_000L

    private fun file(path: String, time: Long) = File(root, path).apply {
        parentFile.mkdirs()
        writeText(path)
        setLastModified(time)
    }

    @Test
    fun `files dated in the future are set to now, others are left alone`() {
        val future = file("CMakeLists.txt", now + threeHours)
        val nested = file("src/game/Level.cpp", now + threeHours)
        val past = file("src/main.cpp", now - threeHours)
        val slightlyAhead = file("README.md", now + 10_000L)  // within the tolerance

        val result = FutureTimestamps.clamp(root, now)

        assertEquals(now, future.lastModified())
        assertEquals(now, nested.lastModified())
        assertEquals(now - threeHours, past.lastModified())
        assertEquals(now + 10_000L, slightlyAhead.lastModified())
        assertTrue(future in result.fixed && nested in result.fixed)
        assertTrue(result.failed.isEmpty())
    }

    @Test
    fun `build output and generated folders are not walked`() {
        val output = file("build/debug/build.ninja", now + threeHours)
        val git = file(".git/HEAD", now + threeHours)
        val external = File(Files.createTempDirectory("nf-future-out").toFile(), "debug/build.ninja").apply {
            parentFile.mkdirs(); writeText(""); setLastModified(now + threeHours)
        }

        FutureTimestamps.clamp(root, now, skipped = setOf(external.parentFile.parentFile))

        assertEquals(now + threeHours, output.lastModified())
        assertEquals(now + threeHours, git.lastModified())
        assertEquals(now + threeHours, external.lastModified())
    }

    @Test
    fun `the report names the files and says why`() {
        file("CMakeLists.txt", now + threeHours)
        val lines = FutureTimestamps.report(FutureTimestamps.clamp(root, now), root)
        assertEquals(1, lines.size)
        assertTrue("CMakeLists.txt" in lines.single() && "time zone" in lines.single())
        assertTrue(FutureTimestamps.report(FutureTimestamps.clamp(root, now), root).isEmpty(), "second build: nothing to say")
    }

    @OptIn(ExperimentalCoroutinesApi::class)
    @Test
    fun `a build fixes the dates before planning and says so`() = runTest {
        val makefile = file("Makefile", now + threeHours)
        val runner = object : ProcessRunner {
            override fun run(spec: ProcessSpec) = emptyFlow<io.nativeforge.core.common.process.ProcessEvent>()
        }
        val io = StandardTestDispatcher(testScheduler)
        val dispatchers = object : DispatcherProvider {
            override val io = io
            override val default = io
        }
        val project = Project(root, ProjectConfig(name = "zip", buildSystem = BuildSystemKind.MAKE))
        val service = BuildService(BuildSystemRegistry.default(), BuildExecutor(runner), dispatchers = dispatchers, clock = { now })

        val events = service.build(BuildRequest(project, FakeToolchain(root))).toList()

        assertEquals(now, makefile.lastModified())
        assertTrue(events.filterIsInstance<BuildEvent.Output>().any { "dated in the future" in it.line })
    }
}
