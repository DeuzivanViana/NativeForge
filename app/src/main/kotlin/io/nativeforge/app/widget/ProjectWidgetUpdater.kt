package io.nativeforge.app.widget

import android.appwidget.AppWidgetManager
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.util.Log
import io.nativeforge.app.NativeForgeApplication
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch

/**
 * Redraws project widgets. Looking a project up reads its `nativeforge.json` (maybe on an SD
 * card) and a custom image is decoded, so every update runs off the main thread.
 */
object ProjectWidgetUpdater {
    private const val TAG = "ProjectWidgets"
    private val scope = CoroutineScope(SupervisorJob())

    /** The widgets of this app that the home screen currently has. */
    fun widgetIds(context: Context): IntArray =
        AppWidgetManager.getInstance(context).getAppWidgetIds(ComponentName(context, ProjectWidgetProvider::class.java))

    /** True when [widgetId] is one of this app's project widgets (not another provider's id). */
    fun isOurWidget(context: Context, widgetId: Int): Boolean =
        widgetId != AppWidgetManager.INVALID_APPWIDGET_ID &&
            AppWidgetManager.getInstance(context).getAppWidgetInfo(widgetId)?.provider ==
            ComponentName(context, ProjectWidgetProvider::class.java)

    /** Redraws every widget, after projects were renamed, restyled, deleted or their storage changed. */
    fun refreshAll(context: Context) {
        val ids = widgetIds(context)
        if (ids.isEmpty()) return
        update(context, ids, forgetOthers = true)
    }

    /**
     * Redraws [widgetIds]. [pending] (from [BroadcastReceiver.goAsync]) is finished afterwards.
     * [forgetOthers] drops bindings of widgets the home screen no longer has.
     */
    fun update(context: Context, widgetIds: IntArray, pending: BroadcastReceiver.PendingResult? = null, forgetOthers: Boolean = false) {
        val app = context.applicationContext
        scope.launch(Dispatchers.IO) {
            try {
                // Created here, off the main thread, when a widget update starts the app's process.
                val container = (app as NativeForgeApplication).container
                if (forgetOthers) container.projectWidgets.retainOnly(widgetIds.toSet())
                val manager = AppWidgetManager.getInstance(app)
                widgetIds.forEach { id ->
                    runCatching {
                        manager.updateAppWidget(id, ProjectWidgetViews.build(app, id, container.projectWidgets.target(id)))
                    }.onFailure { Log.w(TAG, "Could not draw widget $id", it) }
                }
            } finally {
                pending?.finish()
            }
        }
    }

    /** Forgets removed widgets. */
    fun forget(context: Context, widgetIds: IntArray, pending: BroadcastReceiver.PendingResult?) {
        val app = context.applicationContext
        scope.launch(Dispatchers.IO) {
            try {
                (app as NativeForgeApplication).container.projectWidgets.remove(widgetIds.toList())
            } finally {
                pending?.finish()
            }
        }
    }
}
