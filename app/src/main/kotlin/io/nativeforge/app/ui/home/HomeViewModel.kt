package io.nativeforge.app.ui.home

import io.nativeforge.app.R
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.packages.PackageManager
import io.nativeforge.core.project.ProjectRepository
import io.nativeforge.core.toolchain.Toolchain
import io.nativeforge.core.toolchain.ToolchainLayout
import io.nativeforge.core.usecases.ProjectPackages
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallProgress
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import io.nativeforge.core.toolchain.ClangToolchain
import io.nativeforge.core.toolchain.ShellSetup
import io.nativeforge.core.project.model.ProjectAppearance
import io.nativeforge.core.project.model.WidgetSettings
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.SourceFiles
import io.nativeforge.core.vcs.GitCredentials
import io.nativeforge.core.vcs.GitException
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.withContext
import java.io.File
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** Toolchain installation state shown on the home screen. */
sealed interface ToolchainStatus {
    data object Ready : ToolchainStatus
    data class Missing(val components: List<String>) : ToolchainStatus
    data class Installing(val message: String, val progress: Float?) : ToolchainStatus
    data class Failed(val message: String) : ToolchainStatus
}

/** What the project list shows about a project besides its configuration. */
data class ProjectSummary(
    val project: Project,
    val modifiedMillis: Long,
    val sourceFiles: Int,
    /** Current branch when the project is a git repository. */
    val branch: String? = null,
    val changes: Int = 0,
) {
    /** Lowercase name, language, build system, runtime and libraries, for the home search. */
    val searchText: String by lazy {
        val config = project.config
        listOf(project.name, config.language.name, if (config.language.name == "CPP") "c++" else "", config.buildSystem.name, config.runtime.name)
            .plus(config.packages)
            .joinToString(" ")
            .lowercase()
    }
}

/** Progress of "Clone repository". */
data class CloneState(val message: String, val percent: Int? = null, val error: String? = null)

data class HomeUiState(
    val projects: List<ProjectSummary> = emptyList(),
    /** Projects outside the app's storage; without access to files, some are missing from [projects]. */
    val openedFolders: Int = 0,
    val toolchain: ToolchainStatus = ToolchainStatus.Ready,
    val message: String? = null,
    val clone: CloneState? = null,
    /** Goes up when a widget image is picked or cleared, so previews decode the file again. */
    val widgetImageVersion: Int = 0,
)

/**
 * The home screen: project list, new and cloned projects, archives, and the toolchain install.
 * Gets only what it uses (see `homeViewModel` in `di/ViewModelFactories.kt`).
 *
 * @param git created when first used, so the home screen does not load JGit for nothing.
 * @param exportsDirectory where source archives are written; created when asked for.
 */
class HomeViewModel(
    private val repository: ProjectRepository,
    private val packageManager: PackageManager,
    private val projectPackages: ProjectPackages,
    private val toolchain: Toolchain,
    private val layout: ToolchainLayout,
    private val git: () -> GitClient,
    private val exportsDirectory: () -> File,
    private val strings: AppStrings,
    dispatchers: DispatcherProvider,
) : ViewModel() {
    private val _state = MutableStateFlow(HomeUiState())
    val state: StateFlow<HomeUiState> = _state.asStateFlow()

    /**
     * Declared before `init`: [refresh] runs from there, and when the toolchain check returns at
     * once its coroutine reaches `async(summaryDispatcher)` inside the constructor, before later
     * properties are set (a NullPointerException that could crash the home screen).
     *
     * Summaries walk every project and read its git status: heavy, and nobody waits on them, so
     * they run below the UI's priority and don't stutter the list or the New project screen.
     */
    private val io = dispatchers.io
    private val summaryDispatcher = dispatchers.background

    init {
        viewModelScope.launch {
            repository.recoverImports()
            refresh()
        }
        // Write the terminal's start-up files now, so opening the terminal later only starts bash.
        viewModelScope.launch(io) {
            val shell = ShellSetup(layout)
            if (shell.bash.isFile) runCatching { shell.prepare() }
        }
        viewModelScope.launch {
            packageManager.loadInstalled()
            val updated = projectPackages.updateBundled()
            if (updated.isNotEmpty()) _state.update { it.copy(message = strings.get(R.string.home_updated_libraries, updated.joinToString())) }
        }
    }

    fun refresh() {
        viewModelScope.launch {
            val missing = withContext(io) { toolchain.missingComponents() }
            val projects = repository.listProjects()
            val openedFolders = repository.openedFolders().size
            // Each summary walks the project's files and reads its Git status: do several at once.
            val summaries = coroutineScope {
                projects.map { project -> async(summaryDispatcher) { summarize(project) } }.awaitAll()
            }.sortedByDescending { it.modifiedMillis }
            _state.update {
                it.copy(
                    projects = summaries,
                    openedFolders = openedFolders,
                    toolchain = if (missing.isEmpty()) ToolchainStatus.Ready else ToolchainStatus.Missing(missing),
                )
            }
        }
    }

    private fun summarize(project: Project): ProjectSummary {
        var newest = File(project.root, ProjectConfig.FILE_NAME).lastModified()
        var sources = 0
        project.root.walkTopDown()
            .maxDepth(6)
            .onEnter { it == project.root || (!it.name.startsWith(".") && it.name !in SourceFiles.IGNORED_DIRS && !SourceFiles.isSymlink(it)) }
            .filter { it.isFile }
            .take(5000)
            .forEach { file ->
                if (SourceFiles.isCompilable(file) || SourceFiles.isHeader(file)) sources++
                newest = maxOf(newest, file.lastModified())
            }
        val status = if (git().isRepository(project.root)) runCatching { git().status(project.root) }.getOrNull() else null
        return ProjectSummary(project, newest, sources, status?.let { it.branch ?: "main" }, status?.changes?.size ?: 0)
    }

    private var cloneJob: Job? = null
    @Volatile private var cloneCancelled = false

    /**
     * Clones an HTTPS repository into the workspace and opens it as a project. The build
     * system, language and libraries are detected; nothing in the repository runs until
     * the user builds it.
     */
    fun cloneRepository(url: String, name: String, branch: String, credentials: GitCredentials?, onCloned: (String) -> Unit) {
        if (cloneJob?.isActive == true) return
        cloneCancelled = false
        cloneJob = viewModelScope.launch {
            _state.update { it.copy(clone = CloneState(strings.get(R.string.clone_connecting))) }
            val target = when (val dir = repository.directoryFor(name.trim())) {
                is Outcome.Success -> dir.value
                is Outcome.Failure -> {
                    _state.update { it.copy(clone = CloneState("", error = dir.error.message)) }
                    return@launch
                }
            }
            val error = withContext(io) {
                try {
                    git().clone(
                        url = url,
                        target = target,
                        branch = branch.ifBlank { null },
                        credentials = credentials,
                        onProgress = { progress -> _state.update { it.copy(clone = CloneState(progress.task, progress.percent)) } },
                        // Also when the screen goes away: the clone would otherwise finish in the
                        // background and leave a folder that is not a project but blocks its name.
                        isCancelled = { cloneCancelled || cloneJob?.isCancelled == true },
                    )
                    null
                } catch (e: GitException) {
                    if (cloneCancelled) strings.get(R.string.clone_cancelled) else e.message
                }
            }
            if (error != null) {
                _state.update { it.copy(clone = CloneState("", error = error)) }
                return@launch
            }
            when (val imported = repository.importNewDirectory(target)) {
                is Outcome.Success -> {
                    _state.update { it.copy(clone = null) }
                    refresh()
                    onCloned(imported.value.key)
                }
                is Outcome.Failure -> _state.update { it.copy(clone = CloneState("", error = imported.error.message)) }
            }
        }
    }

    fun cancelClone() {
        cloneCancelled = true
        if (cloneJob?.isActive != true) _state.update { it.copy(clone = null) }
    }

    fun dismissClone() {
        if (cloneJob?.isActive != true) _state.update { it.copy(clone = null) }
    }

    /**
     * Creates a project from [template] in the workspace, or in `<parent>/<name>` on the
     * device when [parent] is set. [onCreated] receives the project's key.
     */
    fun createProject(name: String, template: ProjectTemplate, options: ProjectOptions, parent: File?, onCreated: (String) -> Unit) {
        viewModelScope.launch {
            when (val result = repository.create(name.trim(), template, options, parent)) {
                is Outcome.Success -> {
                    refresh()
                    onCreated(result.value.key)
                }
                is Outcome.Failure -> _state.update { it.copy(message = result.error.message) }
            }
        }
    }

    /** Opens a folder of the device as a project, in place. [onOpened] receives the project's key. */
    fun openFolder(directory: File, onOpened: (String) -> Unit) {
        viewModelScope.launch {
            when (val result = repository.openFolder(directory)) {
                is Outcome.Success -> {
                    refresh()
                    onOpened(result.value.key)
                }
                is Outcome.Failure -> _state.update { it.copy(message = result.error.message) }
            }
        }
    }

    /**
     * Copies a folder that cannot be opened in place (a cloud drive, or no file access) into
     * the workspace as a new project called [name].
     */
    fun importCopy(copyInto: (File) -> Int, name: String, onOpened: (String) -> Unit) {
        viewModelScope.launch {
            val target = when (val dir = repository.directoryFor(name)) {
                is Outcome.Success -> dir.value
                is Outcome.Failure -> {
                    _state.update { it.copy(message = dir.error.message) }
                    return@launch
                }
            }
            _state.update { it.copy(message = strings.get(R.string.home_copying, name)) }
            val copied = withContext(io) {
                runCatching { copyInto(target) }.onFailure { SafeFiles.deleteTree(target) }
            }
            copied.exceptionOrNull()?.let { error ->
                _state.update { it.copy(message = strings.get(R.string.home_copy_failed, error.message)) }
                return@launch
            }
            when (val imported = repository.importNewDirectory(target)) {
                is Outcome.Success -> {
                    refresh()
                    _state.update { it.copy(message = strings.plural(R.plurals.home_copied_files, copied.getOrDefault(0), copied.getOrDefault(0))) }
                    onOpened(imported.value.key)
                }
                is Outcome.Failure -> _state.update { it.copy(message = imported.error.message) }
            }
        }
    }

    /** Saves [appearance] (icon and colour in the list and on widgets) into [project]'s `nativeforge.json`. */
    fun setAppearance(project: Project, appearance: ProjectAppearance) {
        updateConfig(project) { it.copy(appearance = appearance) }
    }

    /**
     * Turns [project]'s read-only mode on or off: opened, it can be viewed, built and run, but
     * the editor does not change it (`readOnly` in `nativeforge.json`).
     */
    fun setReadOnly(project: Project, enabled: Boolean) {
        val message = strings.get(if (enabled) R.string.home_project_read_only_on else R.string.home_project_read_only_off, project.name)
        updateConfig(project, savedMessage = message) { it.copy(readOnly = enabled) }
    }

    /**
     * Uses a picked picture for [project]'s home screen widget: [import] writes it (decoded and
     * scaled) to the project's [WidgetSettings.DEFAULT_IMAGE] and returns false when it is not
     * an image. The project then records it in `nativeforge.json`.
     */
    fun setWidgetImage(project: Project, import: (File) -> Boolean) {
        viewModelScope.launch {
            val imported = withContext(io) {
                runCatching { import(File(project.root, WidgetSettings.DEFAULT_IMAGE)) }.getOrDefault(false)
            }
            if (!imported) {
                _state.update { it.copy(message = strings.get(R.string.widget_image_failed)) }
                return@launch
            }
            updateConfig(project, imageChanged = true) { it.copy(widget = it.widget.copy(image = WidgetSettings.DEFAULT_IMAGE)) }
        }
    }

    /** The widget shows the project's icon again; the image file stays in the project. */
    fun clearWidgetImage(project: Project) {
        updateConfig(project, imageChanged = true) { it.copy(widget = it.widget.copy(image = null)) }
    }

    /**
     * Saves a change of how [project] looks into its `nativeforge.json`. The file is read again
     * first so edits made since the list loaded are kept, and its modification time is put back:
     * a new look is not an edit, so the card keeps its place and "edited" time.
     */
    private fun updateConfig(
        project: Project,
        imageChanged: Boolean = false,
        savedMessage: String? = null,
        change: (ProjectConfig) -> ProjectConfig,
    ) {
        viewModelScope.launch {
            val configFile = File(project.root, ProjectConfig.FILE_NAME)
            val modified = withContext(io) { configFile.lastModified() }
            val result = when (val fresh = repository.reload(project)) {
                is Outcome.Success -> repository.saveConfig(fresh.value, change(fresh.value.config))
                is Outcome.Failure -> fresh
            }
            when (result) {
                is Outcome.Success -> {
                    if (modified > 0) withContext(io) { configFile.setLastModified(modified) }
                    _state.update { state ->
                        state.copy(
                            projects = state.projects.map { summary ->
                                if (summary.project.key == project.key) summary.copy(project = result.value) else summary
                            },
                            widgetImageVersion = if (imageChanged) state.widgetImageVersion + 1 else state.widgetImageVersion,
                            message = savedMessage ?: state.message,
                        )
                    }
                }
                is Outcome.Failure -> _state.update { it.copy(message = result.error.message) }
            }
        }
    }

    /** A free name to suggest for a copy of [project]. */
    suspend fun copyName(project: Project): String = withContext(io) { repository.copyName(project) }

    /**
     * Copies [project]'s source into a new workspace project called [name] (see
     * [io.nativeforge.core.project.ProjectRepository.duplicate]); [onCopied] receives its key.
     */
    fun duplicateProject(project: Project, name: String, onCopied: (String) -> Unit) {
        viewModelScope.launch {
            when (val result = repository.duplicate(project, name.trim())) {
                is Outcome.Success -> {
                    refresh()
                    onCopied(result.value.key)
                }
                is Outcome.Failure -> _state.update { it.copy(message = result.error.message) }
            }
        }
    }

    /** Deletes a workspace project, or forgets an opened folder (its files stay on the device). */
    fun deleteProject(project: Project) {
        viewModelScope.launch {
            val result = if (project.isExternal) repository.forget(project) else repository.delete(project)
            (result as? Outcome.Failure)?.let { failure -> _state.update { it.copy(message = failure.error.message) } }
            refresh()
        }
    }

    /**
     * Writes [project]'s source (no build output, caches or Git data) as a .zip to the stream
     * [open] gives, a file the user picked with the system's save dialog.
     */
    fun saveSourceZip(project: Project, open: () -> java.io.OutputStream?) {
        viewModelScope.launch {
            val result = withContext(io) {
                runCatching {
                    val out = open() ?: error(strings.get(R.string.common_write_failed))
                    SourceArchive.write(project, out)
                }
            }
            val message = result.fold(
                onSuccess = { strings.plural(R.plurals.home_zip_saved, it.files, project.name, it.files) },
                onFailure = { strings.get(R.string.home_zip_failed, project.name, it.message ?: it.javaClass.simpleName) },
            )
            _state.update { it.copy(message = message) }
        }
    }

    /**
     * Packs [project]'s source into the app's exports folder (which the share sheet can read
     * through the FileProvider) and hands the file to [onReady]. Older archives are replaced.
     */
    fun shareSourceZip(project: Project, onReady: (File) -> Unit) {
        viewModelScope.launch {
            val result = withContext(io) {
                runCatching {
                    // Each share gets its own folder: the app that receives a zip may read it minutes
                    // later (a mail draft), and a second share must not delete it under its feet.
                    val parent = File(exportsDirectory(), "source")
                    val now = System.currentTimeMillis()
                    parent.listFiles().orEmpty()
                        .filter { now - it.lastModified() > SHARED_ZIP_LIFETIME_MS }
                        .forEach { SafeFiles.deleteTree(it) }
                    val dir = File(parent, "$now-${java.util.UUID.randomUUID().toString().take(8)}").apply { mkdirs() }
                    File(dir, SourceArchive.fileName(project)).also { zip -> zip.outputStream().use { SourceArchive.write(project, it) } }
                }
            }
            result.fold(
                onSuccess = onReady,
                onFailure = { error -> _state.update { it.copy(message = strings.get(R.string.home_zip_failed, project.name, error.message ?: error.javaClass.simpleName)) } },
            )
        }
    }

    private var installJob: Job? = null

    fun installToolchain() {
        // A second tap while installing would start a parallel install into the same prefix.
        if (installJob?.isActive == true) return
        // Show at once that the tap did something: the plan can take a while (package lists, another install).
        _state.update { it.copy(toolchain = ToolchainStatus.Installing(strings.get(R.string.toolchain_starting), null)) }
        installJob = viewModelScope.launch {
            try {
                collectToolchainInstall()
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Throwable) {
                // Never leave the banner on "Starting…": show what went wrong and offer Retry.
                _state.update { it.copy(toolchain = ToolchainStatus.Failed(strings.get(R.string.toolchain_install_stopped, e.message ?: e.javaClass.simpleName))) }
            }
        }
    }

    private suspend fun collectToolchainInstall() {
        var progress = InstallProgress()
        // The message of the last step, kept while download progress updates the byte count.
        var step = ""
        packageManager.install(ClangToolchain.REQUIRED_PACKAGES + ShellSetup.ESSENTIAL_PACKAGES).collect { event ->
            progress = progress.after(event)
            val total = progress.packages
            val status = when (event) {
                is InstallEvent.Preparing -> ToolchainStatus.Installing(event.message, null)
                is InstallEvent.Resolved -> {
                    step = strings.plural(R.plurals.toolchain_installing_packages, total, total)
                    ToolchainStatus.Installing(withBytes(step, progress), progress.fraction)
                }
                is InstallEvent.Downloading -> ToolchainStatus.Installing(withBytes(step, progress), progress.fraction)
                is InstallEvent.Extracting -> {
                    step = strings.get(R.string.toolchain_installing_package, event.pkg.name, progress.installed + 1, total)
                    ToolchainStatus.Installing(withBytes(step, progress), progress.fraction)
                }
                is InstallEvent.Installed -> ToolchainStatus.Installing(withBytes(step, progress), progress.fraction)
                is InstallEvent.Failed -> ToolchainStatus.Failed(event.error.message)
                InstallEvent.Completed -> null
            }
            // Progress arrives often while downloading: skip updates that change nothing on screen.
            if (status != null && status != _state.value.toolchain) _state.update { it.copy(toolchain = status) }
            if (event == InstallEvent.Completed) refresh()
        }
    }

    /** [step] with "12 MB of 140 MB" under it while archives are still downloading. */
    private fun withBytes(step: String, progress: InstallProgress): String {
        if (progress.totalBytes <= 0 || progress.downloadedBytes >= progress.totalBytes) return step
        val bytes = strings.get(R.string.toolchain_downloaded, strings.fileSize(progress.downloadedBytes), strings.fileSize(progress.totalBytes))
        return "$step\n$bytes"
    }

    fun showMessage(text: String) = _state.update { it.copy(message = text) }

    fun consumeMessage() = _state.update { it.copy(message = null) }

    private companion object {
        /** Shared source archives older than this are removed at the next share. */
        const val SHARED_ZIP_LIFETIME_MS = 60L * 60 * 1000
    }
}
