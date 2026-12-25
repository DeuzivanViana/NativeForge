package io.nativeforge.core.usecases

import io.nativeforge.core.build.model.BuildProgress
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.export.ExportRequest
import io.nativeforge.core.export.signing.SigningKeyStore
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.Abi
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.test.runTest
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ExportAppUseCaseTest {
    private val root: File = Files.createTempDirectory("nf-usecase-export").toFile()
    private val program = File(root, "game/build/libmain.so").apply { parentFile.mkdirs(); writeText("elf") }
    private val settings = ExportSettings(appName = "Game", packageId = "com.example.game", versionName = "2.1")
    private val project = Project(
        File(root, "game"),
        ProjectConfig(name = "game", packages = listOf("raylib"), runArguments = listOf("--fast"), export = settings),
    )
    private val key = SigningKeyStore(File(root, "key.p12"), "secret".toCharArray()).loadOrCreate()
    private val requests = mutableListOf<ExportRequest>()
    private var templateCopies = 0
    private var skeletonCopies = 0

    private val raylib = FakePackages.info("raylib")

    private fun useCase(
        builds: FakeBuilds = FakeBuilds(program),
        trusted: Boolean = true,
        result: Outcome<File> = Outcome.Success(File(root, "out.apk")),
    ) = ExportAppUseCase(
        builder = BuildProjectUseCase(FakePackages(), TestToolchain(root), { true }, builds::run),
        isTrusted = { trusted },
        licenseNotices = { _, name -> "$name notices" },
        packageApp = { request -> requests += request; result },
    )

    private fun input(settings: ExportSettings = this.settings) = ExportAppUseCase.Input(
        project = project,
        settings = settings,
        signingKey = key,
        abi = Abi.ARM64_V8A,
        templateApk = { templateCopies++; File(root, "template.apk") },
        bundleSkeleton = { skeletonCopies++; File(root, "skeleton.zip") },
        outputDirectory = File(root, "exports"),
        iconForeground = { byteArrayOf(1, 2, 3) },
    )

    @Test
    fun `an app is built in release, then packaged and signed`() = runTest {
        val builds = FakeBuilds(program)
        val events = useCase(builds).export(input()).toList()

        assertEquals(
            listOf(
                AppExportEvent.CheckingLibraries,
                AppExportEvent.Installing(InstallEvent.Preparing("Resolving")),
                AppExportEvent.Installing(InstallEvent.Downloading(raylib, 0, null)),
                AppExportEvent.Installing(InstallEvent.Extracting(raylib)),
                AppExportEvent.Installing(InstallEvent.Installed(raylib)),
                AppExportEvent.Installing(InstallEvent.Completed),
                AppExportEvent.Building(BuildProgress()),
                AppExportEvent.Packaging(bundle = false, fileName = "com.example.game-2.1.apk"),
                AppExportEvent.Done(File(root, "out.apk"), licenses = File(root, "out-licenses.txt")),
            ),
            events,
        )
        assertEquals(BuildType.RELEASE, builds.requests.single().buildType)
        val request = requests.single()
        assertEquals(File(root, "exports/com.example.game-2.1.apk"), request.outputApk)
        assertEquals(listOf(program), request.binaries.map { it.program })
        assertEquals(Abi.ARM64_V8A, request.binaries.single().abi)
        assertEquals(listOf("--fast"), request.arguments)
        assertEquals(listOf<Byte>(1, 2, 3), request.iconForegroundPng?.toList())
        assertNull(request.bundleSkeleton)
        assertNull(request.assetsDirectory, "the project has no assets folder")
        assertEquals("Game notices", request.licenseNotices)
        assertEquals("Game notices", File(root, "out-licenses.txt").readText())
        assertEquals(0, skeletonCopies, "an APK needs no bundle skeleton")
    }

    @Test
    fun `an app bundle uses the bundle skeleton and the assets folder`() = runTest {
        File(project.root, "assets").mkdirs()
        val aab = settings.copy(format = ExportSettings.Format.AAB, releaseBuild = false)
        useCase().export(input(aab)).toList()

        val request = requests.single()
        assertEquals(File(root, "skeleton.zip"), request.bundleSkeleton)
        assertEquals(File(project.root, "assets"), request.assetsDirectory)
        assertTrue(request.outputApk.name.endsWith(".aab"))
    }

    @Test
    fun `an untrusted project is not built`() = runTest {
        val builds = FakeBuilds(program)
        val events = useCase(builds, trusted = false).export(input()).toList()

        assertEquals(listOf<AppExportEvent>(AppExportEvent.Failed(AppExportFailure.Untrusted)), events)
        assertTrue(builds.requests.isEmpty())
    }

    @Test
    fun `a failed build is not packaged`() = runTest {
        val events = useCase(FakeBuilds(program = null)).export(input()).toList()

        assertEquals(AppExportEvent.Failed(AppExportFailure.Build("undefined symbol: SDL_Init")), events.last(), "the errors come with it")
        assertTrue(requests.isEmpty())
        assertEquals(0, templateCopies, "the template is not even copied")
    }

    @Test
    fun `a failed build that still names a program is not packaged`() = runTest {
        val events = useCase(FakeBuilds(program, success = false)).export(input()).toList()

        assertIs<AppExportFailure.Build>(assertIs<AppExportEvent.Failed>(events.last()).reason)
        assertTrue(requests.isEmpty())
    }

    @Test
    fun `an app with a program linked for 4 KB pages is exported and says so`() = runTest {
        // A 64-bit ELF file with one PT_LOAD segment aligned to 4096 bytes.
        val elf = ByteBuffer.allocate(64 + 56).order(ByteOrder.LITTLE_ENDIAN)
        elf.put(byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), 2, 1, 1))
        elf.putLong(0x20, 64).putShort(0x36, 56).putShort(0x38, 1)
        elf.putInt(64, 1).putLong(64 + 40, 0x100).putLong(64 + 48, 0x1000)
        program.writeBytes(elf.array())

        val events = useCase().export(input()).toList()
        assertEquals(AppExportEvent.Done(File(root, "out.apk"), listOf("libmain.so"), File(root, "out-licenses.txt")), events.last())
    }

    @Test
    fun `a packaging error is reported`() = runTest {
        val error = NfError.Validation("Package id is not valid")
        val events = useCase(result = Outcome.Failure(error)).export(input()).toList()
        assertEquals(AppExportEvent.Failed(AppExportFailure.Packaging(error)), events.last())
    }
}
