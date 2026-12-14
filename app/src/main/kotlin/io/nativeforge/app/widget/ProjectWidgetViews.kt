package io.nativeforge.app.widget

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.view.View
import android.widget.RemoteViews
import io.nativeforge.app.R
import io.nativeforge.core.project.model.ProjectIcon
import io.nativeforge.core.project.widget.ProjectWidgetLook
import io.nativeforge.core.project.widget.WidgetTarget

/** Draws a project widget ([R.layout.widget_project]) for each [WidgetTarget]. */
internal object ProjectWidgetViews {
    /** Pixel side of a custom image: about 52 dp at xxxhdpi, small enough for the launcher's parcel. */
    private const val IMAGE_SIDE = 192
    private const val MISSING_COLOR = 0xFF6B7280.toInt()
    private const val UNBOUND_COLOR = 0xFF475569.toInt()

    fun build(context: Context, widgetId: Int, target: WidgetTarget): RemoteViews =
        when (target) {
            is WidgetTarget.Ready -> ready(context, widgetId, ProjectWidgetLook.of(target.project))
            is WidgetTarget.Missing -> placeholder(
                context,
                widgetId,
                R.drawable.ic_widget_missing,
                MISSING_COLOR,
                context.getString(R.string.widget_missing_label),
            )
            WidgetTarget.Unbound -> placeholder(
                context,
                widgetId,
                R.drawable.ic_widget_add,
                UNBOUND_COLOR,
                context.getString(R.string.widget_unbound_label),
            )
        }

    private fun ready(context: Context, widgetId: Int, look: ProjectWidgetLook): RemoteViews {
        val views = base(context, widgetId, look.label, look.argb.toInt())
        val image = look.image?.let { WidgetImages.round(it, IMAGE_SIDE) }
        when {
            image != null -> {
                views.setImageViewBitmap(R.id.widget_image, image)
                views.setViewVisibility(R.id.widget_image, View.VISIBLE)
                views.setViewVisibility(R.id.widget_icon, View.GONE)
                views.setViewVisibility(R.id.widget_icon_background, View.GONE)
            }
            look.icon == ProjectIcon.INITIALS -> {
                views.setTextViewText(R.id.widget_initials, look.initials)
                views.setViewVisibility(R.id.widget_initials, View.VISIBLE)
                views.setViewVisibility(R.id.widget_icon, View.GONE)
            }
            else -> views.setImageViewResource(R.id.widget_icon, iconResource(look.icon))
        }
        views.setContentDescription(R.id.widget_root, context.getString(R.string.widget_run_description, look.label))
        return views
    }

    private fun placeholder(context: Context, widgetId: Int, icon: Int, color: Int, label: String): RemoteViews =
        base(context, widgetId, label, color).apply {
            setImageViewResource(R.id.widget_icon, icon)
            setContentDescription(R.id.widget_root, label)
        }

    private fun base(context: Context, widgetId: Int, label: String, color: Int): RemoteViews =
        RemoteViews(context.packageName, R.layout.widget_project).apply {
            setTextViewText(R.id.widget_label, label)
            setInt(R.id.widget_icon_background, "setColorFilter", color)
            setOnClickPendingIntent(R.id.widget_root, launchIntent(context, widgetId))
        }

    /**
     * Opens [ProjectWidgetLaunchActivity] (not exported) for this widget. Only the widget id
     * travels: the activity looks up which project it runs, so no path is ever taken from an
     * intent. Immutable, and the data URI keeps one PendingIntent per widget.
     */
    private fun launchIntent(context: Context, widgetId: Int): PendingIntent {
        val intent = Intent(context, ProjectWidgetLaunchActivity::class.java)
            .setData(Uri.parse("nativeforge-widget://run/$widgetId"))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, widgetId)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_NO_ANIMATION)
        return PendingIntent.getActivity(context, widgetId, intent, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
    }

    /** The vector drawable of each [ProjectIcon], the same Material shapes the project list draws. */
    fun iconResource(icon: ProjectIcon): Int = when (icon) {
        ProjectIcon.TERMINAL, ProjectIcon.INITIALS -> R.drawable.ic_project_terminal
        ProjectIcon.LAYERS -> R.drawable.ic_project_layers
        ProjectIcon.GAMEPAD -> R.drawable.ic_project_gamepad
        ProjectIcon.CODE -> R.drawable.ic_project_code
        ProjectIcon.CHIP -> R.drawable.ic_project_chip
        ProjectIcon.BUG -> R.drawable.ic_project_bug
        ProjectIcon.SCIENCE -> R.drawable.ic_project_science
        ProjectIcon.ROCKET -> R.drawable.ic_project_rocket
        ProjectIcon.CONTROLLER -> R.drawable.ic_project_controller
        ProjectIcon.CUBE -> R.drawable.ic_project_cube
        ProjectIcon.BRUSH -> R.drawable.ic_project_brush
        ProjectIcon.PALETTE -> R.drawable.ic_project_palette
        ProjectIcon.MUSIC -> R.drawable.ic_project_music
        ProjectIcon.CAMERA -> R.drawable.ic_project_camera
        ProjectIcon.GLOBE -> R.drawable.ic_project_globe
        ProjectIcon.DATABASE -> R.drawable.ic_project_database
        ProjectIcon.CALCULATOR -> R.drawable.ic_project_calculator
        ProjectIcon.WRENCH -> R.drawable.ic_project_wrench
        ProjectIcon.BOLT -> R.drawable.ic_project_bolt
        ProjectIcon.STAR -> R.drawable.ic_project_star
        ProjectIcon.HEART -> R.drawable.ic_project_heart
        ProjectIcon.TERRAIN -> R.drawable.ic_project_terrain
        ProjectIcon.SPEED -> R.drawable.ic_project_speed
        ProjectIcon.WIDGETS -> R.drawable.ic_project_widgets
        ProjectIcon.BOOK -> R.drawable.ic_project_book
        ProjectIcon.LOCK -> R.drawable.ic_project_lock
        ProjectIcon.PUZZLE -> R.drawable.ic_project_puzzle
        ProjectIcon.NFC -> R.drawable.ic_project_nfc
        ProjectIcon.BLUETOOTH -> R.drawable.ic_project_bluetooth
        ProjectIcon.FOLDER -> R.drawable.ic_project_folder
        ProjectIcon.ANDROID -> R.drawable.ic_project_android
    }
}
