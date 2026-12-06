package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.test.runTest
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** A project the user has not trusted yet never reaches its build scripts. */
class BuildServiceTrustTest {
    private val root: File = Files.createTempDirectory("nf-trust-build").toFile()

    @Test
    fun `an untrusted project fails before any command runs`() = runTest {
        val started = mutableListOf<List<String>>()
        val runner = object : ProcessRunner {
            override fun run(spec: ProcessSpec) = emptyFlow<io.nativeforge.core.common.process.ProcessEvent>().also { started += spec.command }
        }
        val project = Project(File(root, "cloned").apply { mkdirs() }, ProjectConfig(name = "cloned", buildSystem = BuildSystemKind.MAKE))
        val service = BuildService(BuildSystemRegistry.default(), BuildExecutor(runner), isTrusted = { false })
        val events = service.build(BuildRequest(project, FakeToolchain(root))).toList()

        assertTrue(started.isEmpty(), "no process was started: $started")
        assertTrue(events.any { it is BuildEvent.Output && it.line == ProjectTrust.UNTRUSTED_MESSAGE })
        val finished = events.filterIsInstance<BuildEvent.Finished>().single()
        assertFalse(finished.result.success)
    }
}
