package io.nativeforge.core.usecases

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.test.runTest
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

class BuildProjectUseCaseTest {
    private val root: File = Files.createTempDirectory("nf-usecase-build").toFile()
    private val project = Project(File(root, "game"), ProjectConfig(name = "game", packages = listOf("sdl3", "glm")))
    private val builds = FakeBuilds(program = File(root, "game/build/game"))

    private fun useCase(packages: FakePackages, trusted: Boolean = true) =
        BuildProjectUseCase(packages, TestToolchain(root), { trusted }, builds::run)

    @Test
    fun `missing packages are installed before the build, which gets their headers`() = runTest {
        val packages = FakePackages(installed = setOf("glm"))
        val events = useCase(packages).build(project).toList()

        assertEquals(listOf(listOf("sdl3")), packages.installCalls, "only the missing package is installed")
        assertEquals(ProjectBuildEvent.InstallingPackages(listOf("sdl3")), events.first())
        val installEnd = events.indexOfFirst { it is ProjectBuildEvent.Install && it.event == InstallEvent.Completed }
        val buildStart = events.indexOfFirst { it is ProjectBuildEvent.Build }
        assertTrue(installEnd in 0 until buildStart, "the build starts after the install: $events")

        val request = builds.requests.single()
        assertEquals(listOf("sdl3", "glm"), request.dependencies.map { it.name }, "the package installed just now is a build input")
        assertEquals(BuildType.DEBUG, request.buildType)
        assertIs<BuildEvent.Finished>((events.last() as ProjectBuildEvent.Build).event)
    }

    @Test
    fun `a meson project installs meson first and the build sees it`() = runTest {
        val meson = Project(File(root, "m"), ProjectConfig(name = "m", buildSystem = io.nativeforge.core.project.model.BuildSystemKind.MESON, packages = listOf("cython")))
        val packages = FakePackages()
        useCase(packages).build(meson).toList()

        assertEquals(listOf(listOf("meson", "cython")), packages.installCalls)
        assertEquals(listOf("meson", "cython"), builds.requests.single().dependencies.map { it.name })
    }

    @Test
    fun `updated bundled libraries are reported first`() = runTest {
        val packages = FakePackages(installed = setOf("sdl3", "glm"), outdated = listOf("sdl3"))
        val events = useCase(packages).build(project, BuildType.RELEASE).toList()

        assertEquals(ProjectBuildEvent.LibrariesUpdated(listOf("sdl3")), events.first())
        assertTrue(packages.installCalls.isEmpty(), "nothing is missing, nothing is installed")
        assertEquals(BuildType.RELEASE, builds.requests.single().buildType)
    }

    @Test
    fun `a failed install stops before the build`() = runTest {
        val packages = FakePackages(failing = setOf("sdl3"))
        val events = useCase(packages).build(project).toList()

        assertTrue(builds.requests.isEmpty(), "nothing was built")
        assertIs<ProjectBuildEvent.PackagesFailed>(events.last())
        assertTrue(events.none { it is ProjectBuildEvent.Build })
    }

    @Test
    fun `preparing packages alone builds nothing`() = runTest {
        val packages = FakePackages()
        val events = useCase(packages).preparePackages(listOf("sdl3")).toList()

        assertEquals(setOf("sdl3"), packages.installed)
        assertEquals(1, packages.bundledUpdates)
        assertTrue(builds.requests.isEmpty())
        assertTrue(events.none { it is ProjectBuildEvent.PackagesFailed })
    }

    @Test
    fun `the request uses the device toolchain and the installed packages`() {
        val packages = FakePackages(installed = setOf("glm"))
        val request = useCase(packages).request(project)
        assertEquals(project, request.project)
        assertEquals(listOf("glm"), request.dependencies.map { it.name })
    }

    @Test
    fun `as build events, the steps before the build are plain output`() = runTest {
        val packages = FakePackages(installed = setOf("glm"), outdated = listOf("raylib"))
        val lines = useCase(packages).build(project).asBuildEvents().toList()
            .filterIsInstance<BuildEvent.Output>().map { it.line }

        assertEquals(
            listOf("Updated libraries: raylib", "Installing packages: sdl3", "  Resolving", "  downloading sdl3 1", "compiling"),
            lines,
        )
    }

    @Test
    fun `as build events, a failed install ends with a failed build`() = runTest {
        val packages = FakePackages(failing = setOf("sdl3"))
        val events = useCase(packages).build(project).asBuildEvents().toList()

        val error = events.filterIsInstance<BuildEvent.Output>().single { it.stream == OutputStream.STDERR }
        assertEquals("Failed to install sdl3: checksum", error.line)
        val finished = assertIs<BuildEvent.Finished>(events.last())
        assertFalse(finished.result.success)
    }

    @Test
    fun `an untrusted project installs no packages and builds nothing`() = runTest {
        val packages = FakePackages()
        val events = useCase(packages, trusted = false).build(project).toList()

        assertTrue(packages.installCalls.isEmpty() && packages.bundledUpdates == 0 && builds.requests.isEmpty())
        val finished = assertIs<BuildEvent.Finished>((events.last() as ProjectBuildEvent.Build).event)
        assertFalse(finished.result.success)
        assertFalse(useCase(packages, trusted = false).request(project).trusted, "clangd learns it too")
    }

    @Test
    fun `a build for tests asks for every target`() = runTest {
        useCase(FakePackages(installed = setOf("sdl3", "glm"))).build(project, allTargets = true).toList()
        assertTrue(builds.requests.single().allTargets)
    }
}
