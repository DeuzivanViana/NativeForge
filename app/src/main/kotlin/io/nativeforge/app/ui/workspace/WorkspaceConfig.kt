package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.ProjectRepository
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import java.io.File

/**
 * The open project's `nativeforge.json`. It is read again on demand (build, run, dialogs, saving
 * the file), never watched in the background, so edits from a terminal or git apply at the next
 * use. A change of flags or libraries restarts clangd through [intel].
 */
internal class WorkspaceConfig(
    private val host: WorkspaceHost,
    private val repository: ProjectRepository,
    private val intel: WorkspaceIntel,
) {
    private val state get() = host.state

    /**
     * Reads nativeforge.json again and publishes it as the open project. With [refreshIntel]
     * false, the caller restarts clangd itself (a reanalysis would otherwise start it twice).
     */
    suspend fun reload(refreshIntel: Boolean = true): Outcome<Project> {
        val project = host.project ?: return Outcome.Failure(NfError.NotFound(host.strings.get(R.string.workspace_no_project_open)))
        val fresh = repository.reload(project)
        if (fresh is Outcome.Success && fresh.value != project) {
            state.update { it.copy(project = fresh.value) }
            // Restarts clangd only when flags or libraries really changed.
            if (refreshIntel) intel.refresh()
        }
        return fresh
    }

    /** The project with nativeforge.json as it is on disk, or null (with a message) when the file is invalid. */
    suspend fun fresh(): Project? = when (val fresh = reload()) {
        is Outcome.Success -> fresh.value
        is Outcome.Failure -> {
            host.showMessage(fresh.error.message)
            null
        }
    }

    /**
     * Re-reads nativeforge.json, then runs [then] (opening a dialog), so a dialog shows the file
     * as it is now, also after a terminal or git changed it. An invalid file keeps the last values.
     */
    fun refreshThen(then: () -> Unit) {
        host.scope.launch {
            reload()
            then()
        }
    }

    /** Applies changes made in the Build settings dialog. */
    fun update(transform: (ProjectConfig) -> ProjectConfig) {
        if (host.project == null) return
        host.scope.launch {
            // On top of the file as it is now, so hand edits to other fields are kept.
            val project = fresh() ?: return@launch
            save(project, transform(project.config)) ?: return@launch
            host.showMessage(host.strings.get(R.string.build_settings_saved))
        }
    }

    /**
     * Turns read-only mode on or off in nativeforge.json. Unsaved edits are written first, so
     * turning it on never strands them; the editors follow [WorkspaceUiState.readOnly].
     */
    fun setReadOnly(enabled: Boolean) {
        if (host.project == null) return
        host.scope.launch {
            if (enabled) host.saveAll()
            val project = fresh() ?: return@launch
            if (project.config.readOnly != enabled) save(project, project.config.copy(readOnly = enabled)) ?: return@launch
            reloadOpenConfig(project)
            host.showMessage(host.strings.get(if (enabled) R.string.read_only_on else R.string.read_only_off))
        }
    }

    /**
     * Gives the project its own tab width, or null to follow Settings, then runs [then] with the
     * new one in place. The files keep the indentation they have.
     */
    fun setTabWidth(width: Int?, then: () -> Unit) {
        if (host.project == null) return
        host.scope.launch {
            val project = fresh() ?: return@launch
            if (project.config.tabWidth != width) {
                save(project, project.config.copy(tabWidth = width)) ?: return@launch
                reloadOpenConfig(project)
            }
            then()
        }
    }

    /** nativeforge.json open in a tab would otherwise show (and later save) the values from before a change. */
    private fun reloadOpenConfig(project: Project) {
        val path = File(project.root, ProjectConfig.FILE_NAME).path
        if (path in host.documents && path !in state.value.dirtyFiles) host.reloadOpenDocuments()
    }

    /** Writes [config] for [project] and publishes the result; null (with a message) when writing failed. */
    suspend fun save(project: Project, config: ProjectConfig): Project? =
        when (val saved = repository.saveConfig(project, config)) {
            is Outcome.Success -> saved.value.also { value -> state.update { it.copy(project = value) } }
            is Outcome.Failure -> {
                host.showMessage(saved.error.message)
                null
            }
        }

    /** True when [path] is the open project's nativeforge.json. */
    fun isConfigFile(path: String): Boolean {
        val root = host.project?.root ?: return false
        return File(path).absoluteFile == File(root, ProjectConfig.FILE_NAME).absoluteFile
    }
}
