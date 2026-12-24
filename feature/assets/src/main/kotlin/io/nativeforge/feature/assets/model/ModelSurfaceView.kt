package io.nativeforge.feature.assets.model

import android.annotation.SuppressLint
import android.app.ActivityManager
import android.content.Context
import android.opengl.GLSurfaceView
import android.view.Choreographer
import android.view.GestureDetector
import android.view.MotionEvent
import io.nativeforge.core.assets.CameraPreset
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.OrbitCamera
import javax.microedition.khronos.egl.EGL10
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.egl.EGLDisplay
import kotlin.math.hypot

/**
 * View of a model: one finger turns it, two fingers zoom and move it, a double tap resets the
 * camera. It draws only when something changes. The callbacks arrive on the main thread.
 */
@SuppressLint("ViewConstructor")
internal class ModelSurfaceView(
    context: Context,
    mesh: Mesh,
    onTexture: (index: Int, status: TextureStatus) -> Unit,
    onError: (message: String) -> Unit,
) : GLSurfaceView(context) {
    private val renderer = ModelRenderer(
        mesh, BitmapDecoder::decode, ::requestRender,
        onTexture = { index, status -> post { onTexture(index, status) } },
        onError = { message -> post { onError(message) } },
    )

    private val doubleTap = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDoubleTap(e: MotionEvent): Boolean {
            resetCamera()
            return true
        }
    })

    // Middle of the fingers and how far apart they are, at the last event.
    private var lastX = 0f
    private var lastY = 0f
    private var lastSpan = 0f

    private var lastFrameNanos = 0L
    private val spin = object : Choreographer.FrameCallback {
        override fun doFrame(now: Long) {
            if (!renderer.options.autoRotate || !isAttachedToWindow) return
            // A pause of the app is not made up for with a jump.
            val seconds = if (lastFrameNanos == 0L) 0f else minOf((now - lastFrameNanos) / 1e9f, 0.1f)
            lastFrameNanos = now
            move { orbit(seconds * SPIN_DEGREES_PER_SECOND, 0f) }
            Choreographer.getInstance().postFrameCallback(this)
        }
    }

    init {
        setEGLContextClientVersion(3)
        setEGLConfigChooser(SmoothConfigChooser)
        preserveEGLContextOnPause = true
        setRenderer(renderer)
        renderMode = RENDERMODE_WHEN_DIRTY
    }

    fun setOptions(options: ModelViewOptions) {
        if (renderer.options == options) return
        renderer.options = options
        updateSpin()
        requestRender()
    }

    fun resetCamera() = move { reset() }

    fun look(preset: CameraPreset) = move { look(preset) }

    private inline fun move(change: OrbitCamera.() -> OrbitCamera) {
        renderer.camera = renderer.camera.change()
        requestRender()
    }

    private fun updateSpin() {
        Choreographer.getInstance().removeFrameCallback(spin)
        lastFrameNanos = 0L
        if (renderer.options.autoRotate && isAttachedToWindow) Choreographer.getInstance().postFrameCallback(spin)
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        updateSpin()
    }

    override fun onDetachedFromWindow() {
        Choreographer.getInstance().removeFrameCallback(spin)
        super.onDetachedFromWindow()
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        doubleTap.onTouchEvent(event)
        // The finger that is leaving no longer counts.
        val leaving = if (event.actionMasked == MotionEvent.ACTION_POINTER_UP) event.actionIndex else -1
        val fingers = (0 until event.pointerCount).filter { it != leaving }
        val x = fingers.map { event.getX(it) }.average().toFloat()
        val y = fingers.map { event.getY(it) }.average().toFloat()
        val span = if (fingers.size < 2) 0f else fingers.maxOf { hypot(event.getX(it) - x, event.getY(it) - y) }
        if (event.actionMasked == MotionEvent.ACTION_MOVE) {
            val dx = x - lastX
            val dy = y - lastY
            if (fingers.size == 1) {
                move { orbit(dx * DEGREES_PER_PIXEL, dy * DEGREES_PER_PIXEL) }
            } else {
                val factor = if (lastSpan > 0f && span > 0f) span / lastSpan else 1f
                move { zoom(factor).pan(dx, dy, minOf(width, height)) }
            }
        }
        lastX = x; lastY = y; lastSpan = span
        return true
    }

    /** Mouse wheel zoom. */
    override fun onGenericMotionEvent(event: MotionEvent): Boolean {
        if (event.action != MotionEvent.ACTION_SCROLL) return super.onGenericMotionEvent(event)
        move { zoom(if (event.getAxisValue(MotionEvent.AXIS_VSCROLL) > 0) 1.1f else 0.9f) }
        return true
    }

    /** Smooth edges (4 samples per pixel) where the GPU offers them. */
    private object SmoothConfigChooser : EGLConfigChooser {
        override fun chooseConfig(egl: EGL10, display: EGLDisplay): EGLConfig =
            choose(egl, display, depth = 24, samples = 4) ?: choose(egl, display, depth = 16, samples = 4)
                ?: choose(egl, display, depth = 24, samples = 0) ?: choose(egl, display, depth = 16, samples = 0)
                ?: error("No OpenGL ES 3 configuration")

        private fun choose(egl: EGL10, display: EGLDisplay, depth: Int, samples: Int): EGLConfig? {
            val wanted = intArrayOf(
                EGL10.EGL_RED_SIZE, 8, EGL10.EGL_GREEN_SIZE, 8, EGL10.EGL_BLUE_SIZE, 8, EGL10.EGL_DEPTH_SIZE, depth,
                EGL10.EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL10.EGL_SAMPLE_BUFFERS, if (samples > 0) 1 else 0, EGL10.EGL_SAMPLES, samples,
                EGL10.EGL_NONE,
            )
            val found = arrayOfNulls<EGLConfig>(1)
            val count = IntArray(1)
            return if (egl.eglChooseConfig(display, wanted, found, 1, count) && count[0] > 0) found[0] else null
        }

        private const val EGL_OPENGL_ES3_BIT = 0x40
    }

    companion object {
        private const val DEGREES_PER_PIXEL = 0.3f
        private const val SPIN_DEGREES_PER_SECOND = 30f

        /** Asking for a version the phone does not have would end the app on the GL thread. */
        fun isSupported(context: Context): Boolean {
            val manager = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
            return manager.deviceConfigurationInfo.reqGlEsVersion >= 0x30000
        }
    }
}
