package io.nativeforge.app.widget

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.os.Build
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.core.project.model.Project
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

/**
 * "Add to home screen" from the IDE: asks the launcher to place a widget already bound to a
 * project (Android 8+, when the launcher supports it). Otherwise the user adds the widget from
 * the launcher's widget list and picks the project in [ProjectWidgetConfigureActivity].
 */
object ProjectWidgetPinning {
    fun isSupported(context: Context): Boolean =
        AppWidgetManager.getInstance(context).isRequestPinAppWidgetSupported

    /** Shows the launcher's "add widget" prompt for [project]; false when the launcher refused. */
    fun request(context: Context, project: Project): Boolean {
        val manager = AppWidgetManager.getInstance(context)
        if (!manager.isRequestPinAppWidgetSupported) return false
        // The launcher adds the new widget's id to this broadcast once the widget is placed.
        // Mutable for that reason only; the receiver checks the id and the key before binding.
        val callback = Intent(context, WidgetPinnedReceiver::class.java)
            .putExtra(WidgetPinnedReceiver.EXTRA_PROJECT_KEY, project.key)
        val flags = PendingIntent.FLAG_UPDATE_CURRENT or
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) PendingIntent.FLAG_MUTABLE else 0
        val pending = PendingIntent.getBroadcast(context, project.key.hashCode(), callback, flags)
        return manager.requestPinAppWidget(ComponentName(context, ProjectWidgetProvider::class.java), null, pending)
    }
}

/**
 * Binds a widget the launcher just placed through [ProjectWidgetPinning]. Not exported: only
 * this app's own PendingIntent reaches it. The widget id must belong to this app's provider and
 * the project key must open as a project, so a changed extra cannot point a widget elsewhere.
 */
class WidgetPinnedReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val widgetId = intent.getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, AppWidgetManager.INVALID_APPWIDGET_ID)
        val key = intent.getStringExtra(EXTRA_PROJECT_KEY)
        if (key == null || !ProjectWidgetUpdater.isOurWidget(context, widgetId)) return
        val app = context.applicationContext
        val pending = goAsync()
        scope.launch(Dispatchers.IO) {
            try {
                (app as NativeForgeApplication).container.projectWidgets.bindKey(widgetId, key)
            } finally {
                // Drawn either way: bound, or asking for a project.
                ProjectWidgetUpdater.update(app, intArrayOf(widgetId), pending)
            }
        }
    }

    companion object {
        const val EXTRA_PROJECT_KEY = "io.nativeforge.app.widget.PROJECT_KEY"
        private val scope = CoroutineScope(SupervisorJob())
    }
}
