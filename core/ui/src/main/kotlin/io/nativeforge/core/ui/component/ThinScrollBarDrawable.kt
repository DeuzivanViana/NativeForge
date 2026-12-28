package io.nativeforge.core.ui.component

import android.graphics.Canvas
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.PixelFormat
import android.graphics.drawable.Drawable

/**
 * A scroll bar thumb for platform views: a thin rounded line at the outer edge of its bounds,
 * whatever their size, so the area that can be touched stays larger than what is drawn.
 *
 * [color] is asked on every draw, so a theme change needs no new drawable.
 */
class ThinScrollBarDrawable(
    private val vertical: Boolean,
    private val density: Float,
    private val color: (pressed: Boolean) -> Int,
) : Drawable() {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private var alpha = 255
    private var pressed = false

    override fun draw(canvas: Canvas) {
        paint.color = color(pressed)
        paint.alpha = alpha
        val thickness = (if (pressed) PRESSED_DP else THICKNESS_DP) * density
        val edge = EDGE_DP * density
        val radius = thickness / 2
        val b = bounds
        if (vertical) {
            val right = b.right - edge
            canvas.drawRoundRect(right - thickness, b.top + edge, right, b.bottom - edge, radius, radius, paint)
        } else {
            val bottom = b.bottom - edge
            canvas.drawRoundRect(b.left + edge, bottom - thickness, b.right - edge, bottom, radius, radius, paint)
        }
    }

    override fun isStateful(): Boolean = true

    override fun onStateChange(state: IntArray): Boolean {
        val now = android.R.attr.state_pressed in state
        if (now == pressed) return false
        pressed = now
        invalidateSelf()
        return true
    }

    /** Views fade their scroll bars out with it. */
    override fun setAlpha(alpha: Int) {
        this.alpha = alpha
    }

    override fun getAlpha(): Int = alpha

    override fun setColorFilter(colorFilter: ColorFilter?) {
        paint.colorFilter = colorFilter
    }

    @Deprecated("Deprecated in Java")
    override fun getOpacity(): Int = PixelFormat.TRANSLUCENT

    companion object {
        const val THICKNESS_DP = 3f

        /** Slightly wider while dragged, so it shows around the finger. */
        const val PRESSED_DP = 5f

        /** Gap to the edge of the view. */
        const val EDGE_DP = 1f

        /** Room a view has to leave for the bar and its gap. */
        const val SIZE_DP = THICKNESS_DP + EDGE_DP
    }
}
