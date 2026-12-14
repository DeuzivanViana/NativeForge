package io.nativeforge.app.widget

import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.Context
import android.os.Bundle

/**
 * A home screen shortcut that builds and runs one project, like the Run button. Which project
 * each widget runs is chosen in [ProjectWidgetConfigureActivity] (or when the IDE pins one, see
 * [ProjectWidgetPinning]) and kept by [io.nativeforge.core.project.widget.ProjectWidgets].
 */
class ProjectWidgetProvider : AppWidgetProvider() {
    override fun onUpdate(context: Context, manager: AppWidgetManager, widgetIds: IntArray) {
        ProjectWidgetUpdater.update(context, widgetIds, goAsync())
    }

    override fun onAppWidgetOptionsChanged(context: Context, manager: AppWidgetManager, widgetId: Int, options: Bundle) {
        ProjectWidgetUpdater.update(context, intArrayOf(widgetId), goAsync())
    }

    override fun onDeleted(context: Context, widgetIds: IntArray) {
        ProjectWidgetUpdater.forget(context, widgetIds, goAsync())
    }
}
