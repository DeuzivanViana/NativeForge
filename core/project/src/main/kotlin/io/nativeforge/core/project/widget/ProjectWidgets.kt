package io.nativeforge.core.project.widget

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.ProjectRepository
import io.nativeforge.core.project.model.Project

/** What a home screen widget points at right now. */
sealed interface WidgetTarget {
    /** No project chosen yet (a widget just placed, or its binding was lost). */
    data object Unbound : WidgetTarget

    /** The project was deleted, forgotten, or its storage (an SD card) is gone. */
    data class Missing(val key: String) : WidgetTarget

    /** The project, read again from its `nativeforge.json`. */
    data class Ready(val project: Project) : WidgetTarget
}

/**
 * Home screen widgets that run projects. Every lookup goes through [ProjectRepository.open],
 * the same check the IDE uses to open a project: a workspace folder name that stays inside the
 * workspace, or a folder the user opened. So a widget can never point at another folder, even
 * if its stored key were changed.
 */
class ProjectWidgets(
    private val bindings: WidgetBindings,
    private val repository: ProjectRepository,
) {
    suspend fun target(widgetId: Int): WidgetTarget {
        val key = bindings.projectFor(widgetId) ?: return WidgetTarget.Unbound
        return when (val opened = repository.open(key)) {
            is Outcome.Success -> WidgetTarget.Ready(opened.value)
            is Outcome.Failure -> WidgetTarget.Missing(key)
        }
    }

    /** Binds [widgetId] to [project]; false when the project cannot be opened by its key. */
    suspend fun bind(widgetId: Int, project: Project): Boolean = bindKey(widgetId, project.key)

    /** Binds [widgetId] to the project with [key]; false (and nothing stored) unless the IDE would open it. */
    suspend fun bindKey(widgetId: Int, key: String): Boolean {
        if (widgetId <= 0 || !WidgetBindings.isValidKey(key)) return false
        if (repository.open(key) !is Outcome.Success) return false
        bindings.bind(widgetId, key)
        return true
    }

    /** Widgets that run [project], to redraw after its name, look or files change. */
    fun widgetsOf(project: Project): Set<Int> = bindings.widgetsOf(project.key)

    fun remove(widgetIds: Collection<Int>) = bindings.remove(widgetIds)

    fun retainOnly(widgetIds: Set<Int>) = bindings.retainOnly(widgetIds)
}
