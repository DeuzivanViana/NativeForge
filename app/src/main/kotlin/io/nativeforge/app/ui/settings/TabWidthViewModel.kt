package io.nativeforge.app.ui.settings

import android.os.SystemClock
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.nativeforge.app.R
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.app.settings.SettingsRepository
import io.nativeforge.app.ui.progress.TaskStatus
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.project.ProjectIndentation
import io.nativeforge.core.project.ProjectRepository
import kotlinx.coroutines.Job
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Where applying the tab width to the existing projects stands. */
sealed interface TabWidthApply {
    data object Idle : TabWidthApply

    /** Asks before rewriting files: it cannot be undone in the editor. */
    data class Asking(val width: Int) : TabWidthApply
    data class Working(val task: TaskStatus) : TabWidthApply
    data class Done(val summary: String) : TabWidthApply
}

/** The tab width in Settings: new lines and new projects follow it at once, existing projects after a confirmation. */
class TabWidthViewModel(
    private val settings: SettingsRepository,
    private val projects: ProjectRepository,
    private val strings: AppStrings,
    private val dispatchers: DispatcherProvider,
) : ViewModel() {
    private val _state = MutableStateFlow<TabWidthApply>(TabWidthApply.Idle)
    val state: StateFlow<TabWidthApply> = _state.asStateFlow()
    private var job: Job? = null

    private val width get() = settings.settings.value.editor.tabWidth

    /** Saves [width] and, when it changed and there are projects, offers to apply it to them. */
    fun select(width: Int) {
        if (width == this.width) return
        settings.update { it.copy(editor = it.editor.copy(tabWidth = width)) }
        viewModelScope.launch {
            if (projects.listProjects().isNotEmpty() && _state.value == TabWidthApply.Idle) ask()
        }
    }

    fun ask() {
        _state.value = TabWidthApply.Asking(width)
    }

    /** Closes the question or the result; stops a conversion after the file it is at. */
    fun dismiss() {
        job?.cancel()
        _state.value = TabWidthApply.Idle
    }

    /** Gives the source files of every project that is not read-only the tab width. */
    fun applyToProjects() {
        if (_state.value !is TabWidthApply.Asking) return
        val width = width
        val task = TaskStatus(strings.get(R.string.settings_tab_width_applying, width), startedAt = SystemClock.elapsedRealtime())
        _state.value = TabWidthApply.Working(task)
        job = viewModelScope.launch {
            val (readOnly, writable) = projects.listProjects().partition { it.config.readOnly }
            var files = 0
            var changedProjects = 0
            var failed = 0
            writable.forEachIndexed { index, project ->
                _state.value = TabWidthApply.Working(task.copy(detail = project.name, progress = index.toFloat() / writable.size))
                val result = withContext(dispatchers.io) { ProjectIndentation.convert(project.root, width) { ensureActive() } }
                files += result.changed
                failed += result.failed
                if (result.changed > 0) changedProjects++
            }
            _state.value = TabWidthApply.Done(
                listOfNotNull(
                    if (files == 0) strings.get(R.string.settings_tab_width_nothing, width)
                    else strings.get(
                        R.string.settings_tab_width_applied,
                        width,
                        strings.plural(R.plurals.common_file_count, files, files),
                        strings.plural(R.plurals.common_project_count, changedProjects, changedProjects),
                    ),
                    if (failed == 0) null
                    else strings.get(R.string.settings_tab_width_failed, strings.plural(R.plurals.common_file_count, failed, failed)),
                    if (readOnly.isEmpty()) null
                    else strings.get(R.string.settings_tab_width_read_only, readOnly.joinToString(", ") { it.name }),
                ).joinToString("\n\n"),
            )
        }
    }
}
