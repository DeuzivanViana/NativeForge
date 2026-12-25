package io.nativeforge.app.ui.workspace

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.app.testing.FakeProjectPackages
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildResult
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.usecases.BuildProjectUseCase
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.nio.file.Files
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceBuildTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private val compiled = CompletableDeferred<Unit>()

    /** A build of three files whose first two compile until [compiled]. */
    private fun build() = flow {
        val steps = listOf("a.c", "b.c", "c.c").map { BuildStep("Compiling $it", ProcessSpec(listOf("clang"), Files.createTempDirectory("nf").toFile())) }
        emit(BuildEvent.StepLaunched(0, 3, steps[0]))
        emit(BuildEvent.StepLaunched(1, 3, steps[1]))
        compiled.await()
        emit(BuildEvent.Finished(BuildResult(true, null, emptyList(), 10)))
    }

    private suspend fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceBuild> {
        val workspace = Files.createTempDirectory("nf-projects").toFile()
        val project = (FileSystemProjectRepository(workspace).create("Demo", ProjectTemplates.all.first()) as Outcome.Success).value
        val host = FakeWorkspaceHost.inTest(this, project.root)
        val repository = FileSystemProjectRepository(workspace, dispatchers = object : DispatcherProvider {
            override val io = host.io
            override val default = host.io
        })
        host.state.value = host.state.value.copy(project = project)
        val container = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container
        val intel = WorkspaceIntel(host, MutableStateFlow(AppSettings(codeIntelligence = false)), container.toolchain, container.buildProject, container.packageManager)
        val useCase = BuildProjectUseCase(FakeProjectPackages, container.toolchain, { true }, { build() })
        return host to WorkspaceBuild(host, WorkspaceConfig(host, repository, intel), intel, useCase, container.packageManager)
    }

    @Test
    fun `the tap shows at once, before files are saved and the build is planned`() = runTest {
        val (host, builds) = setUp()
        builds.build(runAfterBuild = false) { _, _ -> }
        // Nothing ran yet: this is the state of the very next frame.
        assertEquals(0, host.saveAlls)
        assertEquals(BuildStatus.RUNNING, host.state.value.buildStatus)
        assertEquals("Saving files and reading nativeforge.json…", builds.progress.value?.title)

        advanceUntilIdle()
        val status = assertNotNull(builds.progress.value)
        assertEquals("[1/3] Compiling b.c", status.detail)
        assertEquals(0f, status.progress)

        compiled.complete(Unit)
        advanceUntilIdle()
        assertEquals(BuildStatus.SUCCEEDED, host.state.value.buildStatus)
        assertNull(builds.progress.value)
    }

    @Test
    fun `a build started after a cancelled one keeps its progress`() = runTest {
        val (host, builds) = setUp()
        builds.build(runAfterBuild = false) { _, _ -> }
        advanceUntilIdle()
        builds.cancel()
        assertNull(builds.progress.value)
        assertEquals(BuildStatus.IDLE, host.state.value.buildStatus)

        builds.build(runAfterBuild = false) { _, _ -> }
        advanceUntilIdle()
        assertEquals("[1/3] Compiling b.c", builds.progress.value?.detail)
    }
}
