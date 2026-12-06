package io.nativeforge.feature.metrics

import android.app.Activity
import android.content.Context
import android.graphics.PixelFormat
import android.os.Build
import android.os.IBinder
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.WindowManager
import io.nativeforge.core.common.metrics.FrameCounters
import io.nativeforge.core.common.metrics.MetricsText

/**
 * The graphical runner's overlay: a small window above the program's surface. A tap on it
 * collapses it to one line (FPS) or opens it again; dragging moves it. Touches anywhere
 * else reach the program, and it never takes focus (keyboard and gamepad stay with the
 * program). The collapsed state and position are kept for the next run.
 * Hosts call [onStart], [onStop] and [onDestroy] from the matching activity callbacks.
 *
 * @param frameCounters reads the native frame counter; null when it could not hook any present call.
 */
class PerformanceOverlay(private val activity: Activity, frameCounters: (() -> FrameCounters?)?) {

    private val density = activity.resources.displayMetrics.density
    private val margin = (8 * density).toInt()
    private val prefs = activity.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
    private val view = MetricsOverlayView(activity).apply {
        screenMargin = margin
        collapsed = prefs.getBoolean(KEY_COLLAPSED, false)
        contentDescription = "Performance overlay; tap to collapse or expand, drag to move"
    }
    private val framesExpected = frameCounters != null
    private val monitor = PerformanceMonitor(activity, frameCounters = frameCounters) { update ->
        view.show(
            MetricsText.lines(update.process, update.frames, update.gpu, update.device, framesExpected),
            update.frameHistoryMicros,
            update.frames?.fps,
            compact = MetricsText.compact(update.process, update.frames),
        )
        keepOnScreen()
    }
    private var params: WindowManager.LayoutParams? = null
    private var added = false
    private var destroyed = false

    init {
        view.setOnTouchListener(DragOrTap())
    }

    fun onStart() {
        attachWhenReady()
        monitor.start()
    }

    fun onStop() = monitor.stop()

    fun onDestroy() {
        destroyed = true
        monitor.stop()
        if (added) runCatching { activity.windowManager.removeViewImmediate(view) }
        added = false
    }

    /** A panel window needs its parent's window token, which exists once the activity's window is attached. */
    private fun attachWhenReady() {
        if (added || destroyed) return
        val decor = activity.window.decorView
        decor.windowToken?.let { return attach(it) }
        decor.addOnAttachStateChangeListener(object : View.OnAttachStateChangeListener {
            override fun onViewAttachedToWindow(v: View) {
                v.removeOnAttachStateChangeListener(this)
                if (!added && !destroyed) v.windowToken?.let(::attach)
            }

            override fun onViewDetachedFromWindow(v: View) = Unit
        })
    }

    private fun attach(token: IBinder) {
        val params = WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.TYPE_APPLICATION_PANEL,
            // Touches outside the panel go to the program; the panel never takes key focus.
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
            PixelFormat.TRANSLUCENT,
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = prefs.getInt(KEY_X, margin)
            y = prefs.getInt(KEY_Y, margin)
            this.token = token
            title = "NativeForge performance overlay"
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                // Keep it out from under a camera cutout, in any orientation.
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER
            }
        }
        this.params = params
        added = runCatching { activity.windowManager.addView(view, params) }.isSuccess
        keepOnScreen()
    }

    /** Moves the panel back inside the screen (after a rotation, or a position saved in the other orientation). */
    private fun keepOnScreen() {
        val p = params ?: return
        if (!added) return
        val metrics = activity.resources.displayMetrics
        val x = p.x.coerceIn(0, (metrics.widthPixels - view.width).coerceAtLeast(0))
        val y = p.y.coerceIn(0, (metrics.heightPixels - view.height).coerceAtLeast(0))
        if (x != p.x || y != p.y) move(x, y)
    }

    private fun move(x: Int, y: Int) {
        val p = params ?: return
        p.x = x
        p.y = y
        if (added) runCatching { activity.windowManager.updateViewLayout(view, p) }
    }

    /** A tap collapses or expands the panel; a drag past the touch slop moves it. */
    private inner class DragOrTap : View.OnTouchListener {
        private val slop = ViewConfiguration.get(activity).scaledTouchSlop
        private var downX = 0f
        private var downY = 0f
        private var startX = 0
        private var startY = 0
        private var dragging = false

        override fun onTouch(v: View, event: MotionEvent): Boolean {
            val p = params ?: return false
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downX = event.rawX
                    downY = event.rawY
                    startX = p.x
                    startY = p.y
                    dragging = false
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = event.rawX - downX
                    val dy = event.rawY - downY
                    if (!dragging && dx * dx + dy * dy > slop * slop) dragging = true
                    if (dragging) move(startX + dx.toInt(), startY + dy.toInt())
                }
                MotionEvent.ACTION_UP -> {
                    if (dragging) {
                        keepOnScreen()
                    } else {
                        view.collapsed = !view.collapsed
                        v.performClick()
                    }
                    prefs.edit().putBoolean(KEY_COLLAPSED, view.collapsed).putInt(KEY_X, p.x).putInt(KEY_Y, p.y).apply()
                }
            }
            return true
        }
    }

    private companion object {
        const val PREFS = "performance_overlay"
        const val KEY_COLLAPSED = "collapsed"
        const val KEY_X = "x"
        const val KEY_Y = "y"
    }
}
