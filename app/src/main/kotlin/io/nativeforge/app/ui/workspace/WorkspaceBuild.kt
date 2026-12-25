package io.nativeforge.app.ui.workspace

import android.os.SystemClock
import io.nativeforge.app.R
import io.nativeforge.app.di.AppContainer
import io.nativeforge.app.ui.progress.InstallNarrator
import io.nativeforge.app.ui.progress.TaskStatus
import io.nativeforge.core.build.BuildCleaner
import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildProgress
import io.nativeforge.core.build.system.CMakeProgram
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.packages.PackageManager
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.usecases.BuildProjectUseCase
import io.nativeforge.core.usecases.ProjectBuildEvent
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import kotlin.coroutines.coroutineContext

/**
 * Build and run: installs missing libraries, builds, fills the output panel ([log]) and the
 * diagnostics list, and reports why a program stopped. Also the Libraries dialog, which edits
 * the project's packages and installs them.
 *
 * The steps themselves are [BuildProjectUseCase]'s (shared with the remote IDE and exports);
 * this class only shows them.
 *
 * @param packageManager the package lists and installed packages, for the Libraries dialog.
 */
internal class WorkspaceBuild(
    private val host: WorkspaceHost,
    private val config: WorkspaceConfig,
    private val intel: WorkspaceIntel,
    private val buildProject: BuildProjectUseCase,
    private val packageManager: PackageManager,
) {
    private val state get() = host.state
    private val strings get() = host.strings
    private val output = BuildLog(host.scope)

    /** Build output, apart from the screen state so that a fast build only recomposes the output panel. */
    val log: StateFlow<List<LogLine>> get() = output.lines
    private val _progress = MutableStateFlow<TaskStatus?>(null)

    /** The step a build, an install or a clean is at, or null when none runs. Apart from the screen state like [log]. */
    val progress: StateFlow<TaskStatus?> = _progress.asStateFlow()
    private var steps = BuildProgress()
    private var installs = InstallNarrator(strings)
    private var startedAt = 0L
    private var job: Job? = null
    private var lastArtifact: BuildArtifact? = null

    /**
     * Saves, re-reads nativeforge.json, installs missing packages, builds, and optionally runs
     * the program. Every field of the file (orientation, arguments, flags, libraries…) applies
     * to this build and run, even when it was edited while the project was open.
     */
    fun build(runAfterBuild: Boolean, onRun: (Project, BuildArtifact) -> Unit) =
        launchBuild(allTargets = false) { project ->
            val artifact = lastArtifact
            if (runAfterBuild && artifact != null) onRun(project, artifact)
        }

    /**
     * Builds every target of a CMake or Meson project (the tests too) the same way as [build],
     * then hands its build folder to [onReady], which runs CTest or `meson test` there.
     */
    fun buildTests(onReady: (Project, File) -> Unit) =
        launchBuild(allTargets = true) { project -> onReady(project, withContext(host.io) { ProgramTargets.testBuildDirectory(project) }) }

    /** The programs CMake or Meson reported at the project's last configure, or null when it has not been configured yet. */
    suspend fun cmakePrograms(): List<CMakeProgram>? {
        val project = host.project ?: return null
        return withContext(host.io) { ProgramTargets.programs(project) }
    }

    /** Remembers the CMake target whose program runs ("" lets NativeForge pick). */
    fun setRunTarget(target: String) {
        if (host.project == null) return
        host.scope.launch {
            val project = config.fresh() ?: return@launch
            if (project.config.runTarget == target) return@launch
            config.save(project, project.config.copy(runTarget = target)) ?: return@launch
            host.showMessage(
                if (target.isEmpty()) strings.get(R.string.run_target_saved_automatic) else strings.get(R.string.run_target_saved, target),
            )
        }
    }

    /** Saves and builds (see [build]); [onSucceeded] follows a successful build. */
    private fun launchBuild(allTargets: Boolean, onSucceeded: suspend (Project) -> Unit) {
        if (host.project == null) return
        if (job?.isActive == true) return
        // Before the first suspension: saving, reading the configuration and checking the libraries
        // take time, and the tap must show at once.
        output.clear()
        lastArtifact = null
        startProgress(strings.get(R.string.progress_saving_and_reading, ProjectConfig.FILE_NAME))
        state.update { it.copy(buildStatus = BuildStatus.RUNNING, diagnostics = emptyList(), panelVisible = true) }
        job = host.scope.launch {
            val project = try {
                host.saveAll()
                buildAndReport(allTargets) ?: return@launch
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                // A compiler that cannot start, a full disk: the build failed, it is not still
                // running (the Build button would stay disabled until the project is reopened).
                output.append(strings.get(R.string.build_log_error, e.message ?: e.javaClass.simpleName), true)
                output.flush()
                state.update { it.copy(buildStatus = BuildStatus.FAILED) }
                return@launch
            } finally {
                endProgress(coroutineContext[Job])
                // Also after a failure or cancel: libraries installed by this build still count.
                intel.buildFinished()
            }
            // The build flow ended without a result: never leave the status at RUNNING.
            if (state.value.buildStatus == BuildStatus.RUNNING) state.update { it.copy(buildStatus = BuildStatus.FAILED) }

            if (state.value.buildStatus == BuildStatus.SUCCEEDED) onSucceeded(project)
        }
    }

    private fun startProgress(title: String) {
        startedAt = SystemClock.elapsedRealtime()
        steps = BuildProgress()
        installs = InstallNarrator(strings, startedAt)
        show(title)
    }

    private fun show(title: String, detail: String? = null, fraction: Float? = null) {
        _progress.value = TaskStatus(title, detail, fraction, startedAt)
    }

    /** Clears [progress] at the end of [ended], unless it was cancelled and the next build already started. */
    private fun endProgress(ended: Job?) {
        if (job === ended) _progress.value = null
    }

    /** Re-reads the configuration, installs missing packages and builds; the project built, or null when a step failed (already reported). */
    private suspend fun buildAndReport(allTargets: Boolean): Project? {
        val project = when (val fresh = config.reload()) {
            is Outcome.Success -> fresh.value
            is Outcome.Failure -> {
                output.append(fresh.error.message, true)
                output.append(strings.get(R.string.build_log_fix_config, ProjectConfig.FILE_NAME), false)
                output.flush()
                state.update { it.copy(buildStatus = BuildStatus.FAILED) }
                return null
            }
        }

        var packagesFailed = false
        show(strings.get(R.string.progress_checking_libraries))
        buildProject.build(project, allTargets = allTargets).collect { event ->
            if (event is ProjectBuildEvent.PackagesFailed) packagesFailed = true
            onPrepareEvent(event)
        }
        if (packagesFailed) {
            state.update { it.copy(buildStatus = BuildStatus.FAILED) }
            return null
        }
        return project
    }

    /**
     * "Clean build": deletes what earlier builds left in the build folder (see [BuildCleaner]),
     * so the next build compiles everything. Not while a build runs; no build starts meanwhile.
     */
    fun clean() {
        val project = host.project ?: return
        if (job?.isActive == true) return host.showMessage(strings.get(R.string.build_clean_busy))
        startProgress(strings.get(R.string.progress_cleaning))
        job = host.scope.launch {
            val result = try {
                withContext(host.io) { BuildCleaner.clean(project) }
            } finally {
                _progress.value = null
            }
            lastArtifact = null
            output.clear()
            state.update { it.copy(buildStatus = BuildStatus.IDLE, diagnostics = emptyList()) }
            host.showMessage(
                when {
                    result.failed.isNotEmpty() -> strings.get(R.string.build_clean_failed, result.failed.joinToString(", ") { File(it).name })
                    project.config.buildSystem in OWN_SCRIPT -> strings.get(R.string.build_cleaned_own_script)
                    else -> strings.get(R.string.build_cleaned)
                },
            )
        }
    }

    fun cancel() {
        if (job?.isActive != true) return
        job?.cancel()
        _progress.value = null
        state.update { it.copy(buildStatus = BuildStatus.IDLE) }
        output.append(strings.get(R.string.build_log_cancelled), true)
    }

    /** Shows one step of [BuildProjectUseCase]: updated libraries, the install of missing packages, the build. */
    private fun onPrepareEvent(event: ProjectBuildEvent) {
        when (event) {
            is ProjectBuildEvent.LibrariesUpdated -> output.append(strings.get(R.string.home_updated_libraries, event.names.joinToString()), false)
            is ProjectBuildEvent.InstallingPackages -> output.append(strings.get(R.string.build_log_installing_packages, event.names.joinToString()), isError = false)
            is ProjectBuildEvent.Install -> {
                installs.after(event.event)?.let { _progress.value = it }
                when (val install = event.event) {
                    is InstallEvent.Preparing -> output.append("  ${install.message}", false)
                    is InstallEvent.Downloading -> if (install.bytesRead == 0L) output.append(strings.get(R.string.build_log_downloading, install.pkg.name, install.pkg.version), false)
                    is InstallEvent.Failed -> output.append(install.error.message, true)
                    else -> Unit
                }
            }
            ProjectBuildEvent.PackagesReady -> show(strings.get(R.string.progress_planning_build))
            // Already shown by its InstallEvent.Failed; the build decides what it means.
            is ProjectBuildEvent.PackagesFailed -> Unit
            is ProjectBuildEvent.Build -> onBuildEvent(event.event)
        }
    }

    private fun onBuildEvent(event: BuildEvent) {
        val next = steps.after(event)
        if (next != steps) {
            steps = next
            show(strings.get(R.string.workspace_status_building), next.current, next.fraction)
        }
        when (event) {
            // The log gets the step with its output (StepStarted), so that lines are not mixed.
            is BuildEvent.StepLaunched -> Unit
            is BuildEvent.StepStarted -> output.append("[${event.index + 1}/${event.total}] ${event.step.description}", false)
            is BuildEvent.Output -> output.appendStyled(event.styled, event.stream == OutputStream.STDERR)
            is BuildEvent.DiagnosticReported -> state.update {
                if (it.diagnostics.size >= MAX_DIAGNOSTICS) it else it.copy(diagnostics = it.diagnostics + event.diagnostic)
            }
            is BuildEvent.StepFinished -> if (event.exitCode != 0) output.append(strings.get(R.string.build_log_step_failed, event.exitCode), true)
            is BuildEvent.Finished -> {
                lastArtifact = event.result.artifact
                val seconds = event.result.durationMillis / 1000.0
                output.append(if (event.result.success) strings.get(R.string.build_log_succeeded, seconds) else strings.get(R.string.build_log_failed), !event.result.success)
                output.flush()
                state.update { it.copy(buildStatus = if (event.result.success) BuildStatus.SUCCEEDED else BuildStatus.FAILED) }
                // clangd follows in build() once the build is over (see WorkspaceIntel.buildFinished).
            }
        }
    }

    fun openDiagnostic(diagnostic: Diagnostic) {
        val project = host.project ?: return
        val path = diagnostic.file ?: return
        val file = File(path).let { if (it.isAbsolute) it else File(project.root, path) }
        if (!file.isFile) return
        // The file may still be loading: move the caret once it is shown, in whichever editor shows it.
        host.scope.launch { host.showFile(file)?.goTo(diagnostic.line ?: 1, diagnostic.column ?: 1) }
    }

    /** Shows why a graphical program closed (start-up error or native crash), when the runner reported it. */
    fun reportStartError(error: String?) {
        if (error == null) return
        output.append(strings.get(R.string.build_log_program_stopped), true)
        error.lines().forEach { output.appendStyled("  $it", true, carry = false) }
        output.append(strings.get(R.string.build_log_see_program_log), false)
        state.update { it.copy(panelVisible = true) }
    }

    /** Appends the app's recent log (including the program's process) to the output panel. */
    fun showProgramLog(read: () -> List<String>) {
        host.scope.launch {
            val lines = withContext(host.io) { read() }
            output.append(strings.get(R.string.build_log_program_log_header, lines.size), false)
            lines.forEach { line ->
                // logcat "time" format: "MM-DD hh:mm:ss.mmm L/Tag(pid): message"
                val level = line.substringAfter(' ').substringAfter(' ').firstOrNull()
                // Each logcat line stands alone: lines of other tags come in between.
                output.appendStyled(line, level == 'E' || level == 'F', carry = false)
            }
            state.update { it.copy(panelVisible = true) }
        }
    }

    fun togglePanel() = state.update { it.copy(panelVisible = !it.panelVisible) }

    fun hidePanel() = state.update { it.copy(panelVisible = false) }

    // ---- Libraries dialog ----

    val catalog get() = packageManager.catalog

    /** Every package the project could use: bundled Android libraries first, then Termux. */
    fun loadCatalog() {
        host.scope.launch {
            packageManager.refreshSource(AppContainer.BUNDLED_SOURCE_ID)
            if (packageManager.catalog.value.none { !it.sourceId.startsWith("nativeforge") }) {
                packageManager.refresh()
            }
        }
    }

    /** Replaces the project's libraries and extra flags; missing packages are installed on the next build. */
    fun updateLibraries(packages: List<String>, compilerFlags: List<String>, linkerFlags: List<String>) {
        if (host.project == null) return
        host.scope.launch {
            val project = config.fresh() ?: return@launch
            val updated = project.config.copy(packages = packages.distinct(), compilerFlags = compilerFlags, linkerFlags = linkerFlags)
            val saved = config.save(project, updated) ?: return@launch
            val missing = packages.filterNot(packageManager::isInstalled)
            if (missing.isNotEmpty()) {
                output.append(strings.get(R.string.build_log_installing, missing.joinToString()), false)
                state.update { it.copy(panelVisible = true) }
                var failed = false
                // A build that runs meanwhile installs the same libraries and shows its own progress.
                if (job?.isActive != true) startProgress(strings.get(R.string.progress_checking_libraries))
                try {
                    buildProject.preparePackages(saved.config.packages).collect { event ->
                        if (event is ProjectBuildEvent.PackagesFailed) failed = true
                        onPrepareEvent(event)
                    }
                } finally {
                    if (job?.isActive != true) _progress.value = null
                }
                // The reason of a failure was shown by its event.
                if (!failed) output.append(strings.get(R.string.build_log_libraries_ready), false)
            }
            // Once, with the libraries that are installed now (not again for the install).
            intel.refresh()
        }
    }

    private companion object {
        const val MAX_DIAGNOSTICS = 1000

        /** Build systems that run the project's own script, which may write outputs beside the sources. */
        val OWN_SCRIPT = setOf(BuildSystemKind.MAKE, BuildSystemKind.NINJA)
    }
}
