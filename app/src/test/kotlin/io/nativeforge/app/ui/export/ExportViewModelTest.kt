package io.nativeforge.app.ui.export

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.signing.SigningKeyRepository
import io.nativeforge.app.testing.FakeProjectPackages
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildResult
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.NoOpLogger
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.export.signing.SigningKeyStore
import io.nativeforge.core.export.studio.StudioExportRequest
import io.nativeforge.core.export.studio.StudioProjectExporter
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.usecases.BuildProjectUseCase
import io.nativeforge.core.usecases.ExportAppUseCase
import io.nativeforge.core.usecases.ExportStudioUseCase
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.resetMain
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.test.setMain
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import java.nio.file.Files
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlin.test.assertEquals
import kotlin.test.assertIs

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class ExportViewModelTest {
    private val dispatcher = StandardTestDispatcher()
    private val root = Files.createTempDirectory("nf-export-vm").toFile()
    private val linked = CompletableDeferred<Boolean>()

    @Before
    fun setUp() {
        UncaughtErrors.printInsteadOfExit()
        Dispatchers.setMain(dispatcher)
    }

    @After fun tearDown() = Dispatchers.resetMain()

    /** Links until [linked] says whether that worked. */
    private fun build() = flow {
        val link = BuildStep("Linking libmain.so", ProcessSpec(listOf("clang"), root))
        emit(BuildEvent.StepStarted(2, 3, link))
        val success = linked.await()
        if (!success) emit(BuildEvent.Output(OutputStream.STDERR, "ld.lld: error: unable to find library -lfoo"))
        val program = File(root, "libmain.so").apply { writeText("elf") }
        emit(BuildEvent.Finished(BuildResult(success, BuildArtifact(program, ArtifactKind.EXECUTABLE, emptyList()), emptyList(), 10)))
    }

    /** An Android Studio template with nothing but its (empty) package index. */
    private fun studioTemplate(): File = File(root, "studio-template.zip").also { file ->
        ZipOutputStream(file.outputStream()).use { zip ->
            zip.putNextEntry(ZipEntry(StudioProjectExporter.PACKAGE_INDEX))
            zip.write("""{"packages": []}""".toByteArray())
        }
    }

    private suspend fun TestScope.viewModel(
        writeStudioProject: (StudioExportRequest) -> Outcome<File> = { Outcome.Success(it.outputZip) },
    ): ExportViewModel {
        val dispatchers = object : DispatcherProvider {
            override val io = dispatcher
            override val default = dispatcher
        }
        val repository = FileSystemProjectRepository(File(root, "projects"), dispatchers = dispatchers)
        val project = (repository.create("Demo", ProjectTemplates.all.first()) as Outcome.Success).value
        val container = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container
        val app = ExportAppUseCase(
            builder = BuildProjectUseCase(FakeProjectPackages, container.toolchain, { true }, { build() }),
            isTrusted = { true },
            licenseNotices = { _, _ -> "" },
            packageApp = { Outcome.Success(File(root, "demo.apk")) },
            dispatchers = dispatchers,
        )
        val viewModel = ExportViewModel(
            projectName = project.key,
            projects = repository,
            keys = SigningKeyRepository(File(root, "keys"), vault = null),
            defaultKey = SigningKeyStore(File(root, "key.p12"), "secret".toCharArray()),
            appExport = app,
            webExport = container.exportWeb,
            studioExport = ExportStudioUseCase({ _, _ -> "" }, writeStudioProject, dispatchers),
            copyleftPackages = { emptyList() },
            runtime = ExportRuntime(container.abi, { File(root, "template.apk") }, { File(root, "skeleton.zip") }, ::studioTemplate, { root }),
            strings = container.strings,
            logger = NoOpLogger,
            dispatchers = dispatchers,
        )
        advanceUntilIdle()
        return viewModel
    }

    private fun ExportViewModel.working() = assertIs<ExportStatus.Working>(state.value.status).task

    @Test
    fun `the tap shows at once and the linker step follows`() = runTest(dispatcher) {
        val viewModel = viewModel()
        viewModel.export()
        // Nothing ran yet: this is the state of the very next frame.
        assertEquals("Opening the signing key…", viewModel.working().title)

        advanceUntilIdle()
        assertEquals("Building release…", viewModel.working().title)
        assertEquals("[1/3] Linking libmain.so", viewModel.working().detail)

        linked.complete(true)
        advanceUntilIdle()
        assertEquals(File(root, "demo.apk"), assertIs<ExportStatus.Done>(viewModel.state.value.status).apk)
    }

    @Test
    fun `a failed build shows its errors`() = runTest(dispatcher) {
        val viewModel = viewModel()
        viewModel.export()
        linked.complete(false)
        advanceUntilIdle()
        assertEquals(
            "The build failed:\nld.lld: error: unable to find library -lfoo",
            assertIs<ExportStatus.Failed>(viewModel.state.value.status).message,
        )
    }

    @Test
    fun `an export can be cancelled and started again`() = runTest(dispatcher) {
        val viewModel = viewModel()
        viewModel.export()
        advanceUntilIdle()
        viewModel.cancelExport()
        assertEquals("Cancelling…", viewModel.working().title)
        viewModel.export()
        assertEquals("Cancelling…", viewModel.working().title, "the cancelled export has not ended yet")
        advanceUntilIdle()
        assertEquals(ExportStatus.Idle, viewModel.state.value.status)

        viewModel.export()
        linked.complete(true)
        advanceUntilIdle()
        assertIs<ExportStatus.Done>(viewModel.state.value.status)
    }

    @Test
    fun `an Android Studio project is written without a build and names what it lacks`() = runTest(dispatcher) {
        val requests = mutableListOf<StudioExportRequest>()
        val viewModel = viewModel(writeStudioProject = { requests += it; Outcome.Success(it.outputZip) })
        val packages = viewModel.state.value.project!!.config.packages
        viewModel.update { it.copy(appName = "Renamed") }
        viewModel.exportStudio()
        assertEquals("Writing the project…", assertIs<ExportStatus.Working>(viewModel.state.value.studioStatus).task.title)

        advanceUntilIdle()
        assertIs<ExportStatus.Done>(viewModel.state.value.studioStatus)
        assertEquals("Renamed", requests.single().settings.appName)
        assertEquals("Renamed", requests.single().project.config.export.appName, "nativeforge.json is saved first")
        assertEquals(packages, viewModel.state.value.studioExport?.missingPackages, "the empty index has none of them")
    }

    @Test
    fun `a failed Android Studio export says why`() = runTest(dispatcher) {
        val viewModel = viewModel(writeStudioProject = { error("No space left on device") })
        viewModel.exportStudio()
        advanceUntilIdle()
        assertEquals("No space left on device", assertIs<ExportStatus.Failed>(viewModel.state.value.studioStatus).message)
    }
}
