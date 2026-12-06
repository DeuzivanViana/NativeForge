package io.nativeforge.feature.metrics

import android.app.Activity
import android.graphics.PixelFormat
import android.os.Build
import android.os.IBinder
import android.view.Gravity
import android.view.View
import android.view.WindowManager
import io.nativeforge.core.common.metrics.FrameCounters
import io.nativeforge.core.common.metrics.MetricsText

/**
 * The graphical runner's overlay: a small window above the program's surface that never
 * takes touches or focus, so the program gets all input and keeps running as before.
 * Hosts call [onStart], [onStop] and [onDestroy] from the matching activity callbacks.
 *
 * @param frameCounters reads the native frame counter; null when it could not hook any present call.
 */
class PerformanceOverlay(private val activity: Activity, frameCounters: (() -> FrameCounters?)?) {

    private val view = MetricsOverlayView(activity)
    private val framesExpected = frameCounters != null
    private val monitor = PerformanceMonitor(activity, frameCounters = frameCounters) { update ->
        view.show(
            MetricsText.lines(update.process, update.frames, update.gpu, update.device, framesExpected),
            update.frameHistoryMicros,
            update.frames?.fps,
        )
    }
    private var added = false
    private var destroyed = false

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
        val margin = (8 * activity.resources.displayMetrics.density).toInt()
        val params = WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.TYPE_APPLICATION_PANEL,
            WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE or WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE,
            PixelFormat.TRANSLUCENT,
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = margin
            y = margin
            this.token = token
            title = "NativeForge performance overlay"
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                // Keep it out from under a camera cutout, in any orientation.
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_NEVER
            }
        }
        added = runCatching { activity.windowManager.addView(view, params) }.isSuccess
    }
}
