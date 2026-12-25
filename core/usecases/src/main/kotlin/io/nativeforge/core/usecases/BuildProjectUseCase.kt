package io.nativeforge.core.usecases

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.model.BuildResult
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.Toolchain
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.transform

/** What happens while a project is prepared and built, in order. */
sealed interface ProjectBuildEvent {
    /** Bundled libraries that were reinstalled because the app shipped new builds of them. */
    data class LibrariesUpdated(val names: List<String>) : ProjectBuildEvent

    /** The project's packages that are missing and are about to be installed. */
    data class InstallingPackages(val names: List<String>) : ProjectBuildEvent

    /** Progress of that install. */
    data class Install(val event: InstallEvent) : ProjectBuildEvent

    /** The install failed (its [InstallEvent.Failed] came just before): nothing is built, and nothing follows. */
    data class PackagesFailed(val error: NfError) : ProjectBuildEvent

    /** Every package is there and the build is about to be planned. */
    data object PackagesReady : ProjectBuildEvent

    /** The build itself; the last one is [BuildEvent.Finished]. */
    data class Build(val event: BuildEvent) : ProjectBuildEvent
}

/**
 * Builds a project the same way wherever the build starts (the Build button, the remote web
 * IDE, an export): bundled libraries are brought up to date, the project's missing packages
 * are installed, and then the project is built with the headers and libraries of every
 * package it lists.
 *
 * Without the install step, clang would quietly use Termux's copies of a library's headers,
 * which an exported app does not contain. Keeping these steps in one place means the three
 * callers can no longer drift apart.
 *
 * @param isTrusted whether the user trusts the project (see [ProjectTrust]); nothing is installed
 *   or built for one that is not trusted, and clangd ignores its risky settings.
 * @param runBuild runs one build, normally [io.nativeforge.core.build.BuildService.build].
 */
class BuildProjectUseCase(
    private val packages: ProjectPackages,
    private val toolchain: Toolchain,
    private val isTrusted: (Project) -> Boolean,
    private val runBuild: (BuildRequest) -> Flow<BuildEvent>,
) {
    /**
     * The request [project] builds with: the device toolchain and the installed packages it
     * lists. clangd uses the same one, so it sees the flags and headers the build sees.
     * [allTargets]: see [BuildRequest.allTargets].
     */
    fun request(project: Project, buildType: BuildType = BuildType.DEBUG, allTargets: Boolean = false): BuildRequest = BuildRequest(
        project = project,
        toolchain = toolchain,
        buildType = buildType,
        dependencies = packages.nativeDependencies(packageNames(project)),
        allTargets = allTargets,
        trusted = isTrusted(project),
    )

    /** The packages a build of [project] needs: its build system's own (Meson) and the project's. */
    fun packageNames(project: Project): List<String> =
        (project.config.buildSystem.toolPackages + project.config.packages).distinct()

    /**
     * Updates the bundled libraries and installs those of [names] that are missing. Ends with
     * [ProjectBuildEvent.PackagesFailed] when the install failed.
     */
    fun preparePackages(names: List<String>): Flow<ProjectBuildEvent> = flow {
        val updated = packages.updateBundled()
        if (updated.isNotEmpty()) emit(ProjectBuildEvent.LibrariesUpdated(updated))
        val missing = names.filterNot(packages::isInstalled)
        if (missing.isEmpty()) return@flow
        emit(ProjectBuildEvent.InstallingPackages(missing))
        var failure: NfError? = null
        packages.install(missing).collect { event ->
            emit(ProjectBuildEvent.Install(event))
            if (event is InstallEvent.Failed) failure = event.error
        }
        failure?.let { emit(ProjectBuildEvent.PackagesFailed(it)) }
    }

    /**
     * [preparePackages] for the project's packages, then the build unless that failed.
     * [allTargets] builds every target and looks for no program, before running the tests.
     */
    fun build(project: Project, buildType: BuildType = BuildType.DEBUG, allTargets: Boolean = false): Flow<ProjectBuildEvent> = flow {
        if (!isTrusted(project)) {
            emit(ProjectBuildEvent.Build(BuildEvent.Output(OutputStream.STDERR, ProjectTrust.UNTRUSTED_MESSAGE)))
            emit(ProjectBuildEvent.Build(BuildEvent.Finished(BuildResult(false, null, emptyList(), 0))))
            return@flow
        }
        var failed = false
        preparePackages(packageNames(project)).collect { event ->
            emit(event)
            if (event is ProjectBuildEvent.PackagesFailed) failed = true
        }
        if (failed) return@flow
        emit(ProjectBuildEvent.PackagesReady)
        // Asked for only now: the packages just installed are build inputs too.
        runBuild(request(project, buildType, allTargets)).collect { emit(ProjectBuildEvent.Build(it)) }
    }
}

/**
 * The steps before the build written as build output, in English, followed by the build's own
 * events; a failed install ends with a failed [BuildEvent.Finished]. For logs that only show
 * build events, such as the remote web IDE's output panel.
 */
fun Flow<ProjectBuildEvent>.asBuildEvents(): Flow<BuildEvent> = transform { event ->
    when (event) {
        is ProjectBuildEvent.LibrariesUpdated -> emit(stdout("Updated libraries: ${event.names.joinToString()}"))
        is ProjectBuildEvent.InstallingPackages -> emit(stdout("Installing packages: ${event.names.joinToString()}"))
        is ProjectBuildEvent.Install -> when (val install = event.event) {
            is InstallEvent.Preparing -> emit(stdout("  ${install.message}"))
            is InstallEvent.Downloading -> if (install.bytesRead == 0L) emit(stdout("  downloading ${install.pkg.name} ${install.pkg.version}"))
            is InstallEvent.Failed -> emit(BuildEvent.Output(OutputStream.STDERR, install.error.message))
            else -> Unit
        }
        ProjectBuildEvent.PackagesReady -> Unit
        is ProjectBuildEvent.PackagesFailed -> emit(BuildEvent.Finished(BuildResult(false, null, emptyList(), 0)))
        is ProjectBuildEvent.Build -> emit(event.event)
    }
}

private fun stdout(line: String) = BuildEvent.Output(OutputStream.STDOUT, line)
