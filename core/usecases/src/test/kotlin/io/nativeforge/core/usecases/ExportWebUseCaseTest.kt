package io.nativeforge.core.usecases

import io.nativeforge.core.build.model.BuildProgress
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.export.web.WebExport
import io.nativeforge.core.export.web.WebExportRequest
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.toolchain.ToolchainLayout
import io.nativeforge.core.toolchain.WasiToolchain
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.test.runTest
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertSame
import kotlin.test.assertTrue

class ExportWebUseCaseTest {
    private val root: File = Files.createTempDirectory("nf-usecase-web").toFile()
    private val layout = ToolchainLayout(File(root, "files"))
    private val host = TestToolchain(layout.prefix)
    private val wasi = WasiToolchain(host, layout)
    private val settings = ExportSettings(appName = "Hello", packageId = "com.example.hello")
    private val project = Project(
        File(root, "hello").apply { mkdirs() },
        ProjectConfig(name = "hello", buildSystem = BuildSystemKind.CMAKE, linkerFlags = listOf("-lncursesw", "-lm"), export = settings),
    )
    private val requests = mutableListOf<WebExportRequest>()
    private val page = WebExport(File(root, "out/index.html"), File(root, "out/hello-web.zip"))

    private fun useCase(packages: FakePackages = FakePackages(), builds: FakeBuilds = FakeBuilds(File(root, "hello.wasm")), trusted: Boolean = true) =
        ExportWebUseCase(
            toolchain = host,
            wasi = { wasi },
            packages = packages,
            isTrusted = { trusted },
            runBuild = builds::run,
            licenseNotices = { names, title -> "$title: $names" },
            packageWeb = { requests += it; Outcome.Success(page) },
        )

    private fun installCompiler() = host.cCompiler.apply { parentFile.mkdirs(); writeText("") }

    private fun installWasi() {
        File(wasi.sysroot, "lib/${WasiToolchain.TARGET}/libc.a").apply { parentFile.mkdirs(); writeText("") }
        wasi.linker.apply { parentFile.mkdirs(); writeText("") }
    }

    @Test
    fun `the check says what stands in the way, in order`() {
        val graphical = project.copy(config = project.config.copy(runtime = RuntimeKind.NATIVE_ACTIVITY))
        assertEquals(WebExportCheck.NotConsole, useCase().check(graphical))
        assertEquals(WebExportCheck.Untrusted, useCase(trusted = false).check(project))
        assertEquals(WebExportCheck.NoToolchain, useCase().check(project))

        installCompiler()
        val sized = FakePackages(sizes = mapOf(WasiToolchain.PACKAGE to 42L))
        assertEquals(WebExportCheck.NeedsDownload(listOf(WasiToolchain.PACKAGE, "lld"), 42L), useCase(sized).check(project))

        installWasi()
        assertEquals(WebExportCheck.Ready, useCase().check(project))
    }

    @Test
    fun `a console program is built for the web in a folder of its own and packaged`() = runTest {
        installCompiler()
        installWasi()
        val builds = FakeBuilds(File(root, "hello.wasm"))
        val events = useCase(builds = builds).export(project, settings, File(root, "exports")).toList()

        assertEquals(listOf(WebExportEvent.Compiling(BuildProgress()), WebExportEvent.Packaging("hello-web.zip"), WebExportEvent.Done(page)), events)
        val request = builds.requests.single()
        assertSame(wasi, request.toolchain)
        assertEquals(BuildSystemKind.SINGLE, request.project.config.buildSystem)
        assertEquals(File(project.buildDirectory, "web"), request.project.buildDirectory)
        assertEquals(listOf("-lm"), request.project.config.linkerFlags, "Android's curses gives way to the web curses")
        val packaged = requests.single()
        assertEquals(File(root, "exports/web/hello"), packaged.outputDirectory)
        assertEquals(File(root, "exports/hello-web.zip"), packaged.outputZip)
        assertEquals("Hello", packaged.title)
        assertEquals("Hello: []", packaged.licenseNotices)
    }

    @Test
    fun `the WASI sysroot is downloaded first when missing`() = runTest {
        installCompiler()
        val packages = FakePackages()
        val events = useCase(packages).export(project, settings, File(root, "exports")).toList()

        assertEquals(listOf(listOf(WasiToolchain.PACKAGE, "lld")), packages.installCalls)
        assertIs<WebExportEvent.Installing>(events.first())
        assertTrue(WebExportEvent.Installing(InstallEvent.Extracting(FakePackages.info(WasiToolchain.PACKAGE))) in events)
    }

    @Test
    fun `a failed download stops the export`() = runTest {
        installCompiler()
        val builds = FakeBuilds(File(root, "hello.wasm"))
        val events = useCase(FakePackages(failing = setOf(WasiToolchain.PACKAGE)), builds).export(project, settings, root).toList()

        val failed = assertIs<WebExportEvent.Failed>(events.last())
        assertIs<WebExportFailure.Packages>(failed.reason)
        assertTrue(builds.requests.isEmpty())
    }

    @Test
    fun `a failed build reports its errors and a missing library`() = runTest {
        installCompiler()
        installWasi()
        val events = useCase(builds = FakeBuilds(program = null)).export(project, settings, root).toList()

        val failed = assertIs<WebExportEvent.Failed>(events.last())
        val reason = assertIs<WebExportFailure.Build>(failed.reason)
        assertTrue(reason.missingLibrary, "undefined symbols point to a library without a web version")
        assertTrue(requests.isEmpty())
    }

    @Test
    fun `a cython project gets python for wasm and its modules compiled`() = runTest {
        installCompiler()
        installWasi()
        host.python.apply { parentFile.mkdirs(); writeText("") }
        val module = File(project.root, "src/main.pyx").apply { parentFile.mkdirs(); writeText("print('hi')") }
        val packages = FakePackages(tools = mapOf("cython" to mapOf("cython" to File("/libs/cython/cython.py"))))
        val builds = FakeBuilds(File(root, "hello.wasm"))
        val events = useCase(packages, builds).export(project, settings, File(root, "exports")).toList()

        assertEquals(WebExportEvent.Done(page), events.last())
        assertEquals(listOf(listOf(WasiToolchain.PYTHON_PACKAGE, WasiToolchain.CYTHON_PACKAGE)), packages.installCalls)
        val python = builds.requests.single().dependencies.single { it.name == WasiToolchain.WEB_PYTHON }
        assertEquals(listOf("/libs/cython/cython.py", "--embed"), python.generators.single().inputArguments[module])
    }

    @Test
    fun `projects without python do not install it`() = runTest {
        installCompiler()
        installWasi()
        val packages = FakePackages()
        useCase(packages).export(project, settings, File(root, "exports")).toList()
        assertTrue(packages.installCalls.isEmpty())
    }
}
