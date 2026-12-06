package io.nativeforge.feature.metrics

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.util.TypedValue
import android.view.View
import kotlin.math.ceil
import kotlin.math.max
import kotlin.math.min

/**
 * Draws the performance overlay's text lines and, for graphical programs, a frame time graph.
 * It only redraws when given new values (about once a second).
 *
 * @param strip a full-width bar (the console) instead of a small floating panel.
 */
class MetricsOverlayView(context: Context, private val strip: Boolean = false) : View(context) {

    private val density = resources.displayMetrics.density
    private val padding = 6 * density
    private val graphHeight = 30 * density
    private val graphGap = 4 * density

    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.MONOSPACE
        textSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 10.5f, resources.displayMetrics)
        color = TEXT
    }
    private val background = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = if (strip) STRIP_BACKGROUND else PANEL_BACKGROUND }
    private val barPaint = Paint()
    private val guidePaint = Paint().apply {
        color = GUIDE
        strokeWidth = max(1f, density)
    }
    private val rect = RectF()
    private val lineHeight = textPaint.fontMetrics.let { it.descent - it.ascent + 2 * density }

    private var lines: List<String> = listOf("Measuring…")
    private var firstLineColor = TEXT
    private var graph: IntArray? = null

    /** Shows new values; [frameMicros] adds the frame time graph (null hides it). */
    fun show(lines: List<String>, frameMicros: IntArray? = null, fps: Double? = null) {
        val relayout = lines.size != this.lines.size || (frameMicros == null) != (graph == null) ||
            lines.zip(this.lines).any { (a, b) -> a.length != b.length }
        this.lines = lines
        graph = frameMicros?.takeIf { it.isNotEmpty() }
        firstLineColor = when {
            fps == null -> TEXT
            fps >= 50 -> GOOD
            fps >= 28 -> FAIR
            else -> POOR
        }
        if (relayout) requestLayout()
        invalidate()
    }

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val textWidth = lines.maxOfOrNull { textPaint.measureText(it) } ?: 0f
        val contentWidth = ceil(max(textWidth, if (graph != null) GRAPH_MIN_WIDTH_DP * density else 0f) + 2 * padding).toInt()
        val width = if (strip) MeasureSpec.getSize(widthMeasureSpec) else resolveSize(contentWidth, widthMeasureSpec)
        val height = ceil(2 * padding + lines.size * lineHeight + (if (graph != null) graphHeight + graphGap else 0f)).toInt()
        setMeasuredDimension(width, resolveSize(height, heightMeasureSpec))
    }

    override fun onDraw(canvas: Canvas) {
        rect.set(0f, 0f, width.toFloat(), height.toFloat())
        if (strip) canvas.drawRect(rect, background) else canvas.drawRoundRect(rect, 6 * density, 6 * density, background)
        var baseline = padding - textPaint.fontMetrics.ascent
        lines.forEachIndexed { index, line ->
            textPaint.color = if (index == 0) firstLineColor else TEXT
            canvas.drawText(line, padding, baseline, textPaint)
            baseline += lineHeight
        }
        graph?.let { drawGraph(canvas, it, top = padding + lines.size * lineHeight + graphGap) }
    }

    /** One bar per frame, newest on the right; the line marks 16.7 ms (60 FPS). */
    private fun drawGraph(canvas: Canvas, micros: IntArray, top: Float) {
        val left = padding
        val right = width - padding
        val bottom = top + graphHeight
        val scaleMicros = min(max(micros.max(), 2 * FRAME_60_MICROS), 6 * FRAME_60_MICROS).toFloat()
        val barWidth = (right - left) / GRAPH_BARS
        val first = max(0, micros.size - GRAPH_BARS)
        for (i in first until micros.size) {
            val value = micros[i]
            if (value <= 0) continue
            val x = right - (micros.size - i) * barWidth
            val barTop = bottom - min(1f, value / scaleMicros) * graphHeight
            barPaint.color = when {
                value <= FRAME_60_MICROS * 1.05 -> GOOD
                value <= 2.1 * FRAME_60_MICROS -> FAIR
                else -> POOR
            }
            canvas.drawRect(x, barTop, x + max(1f, barWidth - density * 0.5f), bottom, barPaint)
        }
        val guide = bottom - FRAME_60_MICROS / scaleMicros * graphHeight
        canvas.drawLine(left, guide, right, guide, guidePaint)
    }

    private companion object {
        const val FRAME_60_MICROS = 16_667
        const val GRAPH_BARS = 120
        const val GRAPH_MIN_WIDTH_DP = 180
        val TEXT = Color.rgb(0xEE, 0xEE, 0xEE)
        val GOOD = Color.rgb(0x6C, 0xE0, 0x7A)
        val FAIR = Color.rgb(0xF2, 0xC9, 0x4C)
        val POOR = Color.rgb(0xFF, 0x6B, 0x6B)
        val GUIDE = Color.argb(0x90, 0xFF, 0xFF, 0xFF)
        val PANEL_BACKGROUND = Color.argb(0x99, 0, 0, 0)
        val STRIP_BACKGROUND = Color.rgb(0x1E, 0x1E, 0x24)
    }
}
