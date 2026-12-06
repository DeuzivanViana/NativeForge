package io.nativeforge.feature.metrics

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.util.TypedValue
import android.view.View
import io.nativeforge.core.common.metrics.MetricsText
import kotlin.math.ceil
import kotlin.math.max
import kotlin.math.min

/**
 * Draws the performance overlay's text lines and, for graphical programs, a frame time graph.
 * It only redraws when given new values (about once a second). The expanded panel is at
 * least [MIN_WIDTH_DP] wide, which fits every line on a phone in portrait. On a narrower
 * screen (or with a large system font) the text shrinks to fit, down to [MIN_TEXT_SP];
 * only past that do lines wrap at their " · " separators, so nothing is ever cut off.
 *
 * @param strip a full-width bar (the console) instead of a small floating panel.
 */
class MetricsOverlayView(context: Context, private val strip: Boolean = false) : View(context) {

    /** Collapsed: only the compact line (FPS, or CPU and RAM), no graph. */
    var collapsed = false
        set(value) {
            if (field == value) return
            field = value
            requestLayout()
            invalidate()
        }

    /** Space kept free on each side of the screen (the panel's window offset). */
    var screenMargin = 0

    private val density = resources.displayMetrics.density
    private val padding = 6 * density
    private val graphHeight = 30 * density
    private val graphGap = 4 * density

    private val baseTextSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, TEXT_SP, resources.displayMetrics)
    private val minTextSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, MIN_TEXT_SP, resources.displayMetrics)
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.MONOSPACE
        textSize = baseTextSize
        color = TEXT
    }
    private val background = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = if (strip) STRIP_BACKGROUND else PANEL_BACKGROUND }
    private val barPaint = Paint()
    private val guidePaint = Paint().apply {
        color = GUIDE
        strokeWidth = max(1f, density)
    }
    private val rect = RectF()
    private var lineHeight = lineHeightFor(baseTextSize)

    private fun lineHeightFor(size: Float): Float {
        textPaint.textSize = size
        return textPaint.fontMetrics.let { it.descent - it.ascent + 2 * density }
    }

    private var lines: List<String> = listOf(context.getString(R.string.metrics_measuring))
    private var compactLine = context.getString(R.string.metrics_measuring)
    private var firstLineColor = TEXT
    private var graph: IntArray? = null

    /** What onDraw draws: the wrapped lines, each with the index of the line it came from. */
    private var drawn: List<Pair<String, Int>> = emptyList()

    /**
     * Shows new values; [frameMicros] adds the frame time graph (null hides it) and [compact]
     * is the line shown while [collapsed].
     */
    fun show(lines: List<String>, frameMicros: IntArray? = null, fps: Double? = null, compact: String = lines.firstOrNull().orEmpty()) {
        this.lines = lines
        compactLine = compact
        graph = frameMicros?.takeIf { it.isNotEmpty() }
        firstLineColor = when {
            fps == null -> TEXT
            fps >= 50 -> GOOD
            fps >= 28 -> FAIR
            else -> POOR
        }
        // Text widths change with the values; a layout pass of this one small view is cheap.
        requestLayout()
        invalidate()
    }

    private val showsGraph get() = graph != null && !collapsed

    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val screenLimit = resources.displayMetrics.widthPixels - 2 * screenMargin
        val specLimit = if (MeasureSpec.getMode(widthMeasureSpec) == MeasureSpec.UNSPECIFIED) Int.MAX_VALUE else MeasureSpec.getSize(widthMeasureSpec)
        val maxWidth = min(specLimit, screenLimit).coerceAtLeast((60 * density).toInt())
        val shown = if (collapsed) listOf(compactLine) else lines
        val room = maxWidth - 2 * padding
        // Shrink the text until the widest line fits (monospace: width scales with size), then wrap what still does not.
        textPaint.textSize = baseTextSize
        val widest = shown.maxOfOrNull { textPaint.measureText(it) } ?: 0f
        val size = if (widest <= room) baseTextSize else max(minTextSize, baseTextSize * room / widest * 0.98f) // text width is not exactly linear in size (hinting)
        lineHeight = lineHeightFor(size)
        drawn = MetricsText.wrap(shown, room, textPaint::measureText)
        val textWidth = drawn.maxOfOrNull { textPaint.measureText(it.first) } ?: 0f
        val floor = if (collapsed) 0f else MIN_WIDTH_DP * density
        val contentWidth = min(ceil(max(textWidth + 2 * padding, floor)).toInt(), maxWidth)
        val width = if (strip) MeasureSpec.getSize(widthMeasureSpec) else contentWidth
        val height = ceil(2 * padding + drawn.size * lineHeight + (if (showsGraph) graphHeight + graphGap else 0f)).toInt()
        setMeasuredDimension(width, resolveSize(height, heightMeasureSpec))
    }

    override fun onDraw(canvas: Canvas) {
        rect.set(0f, 0f, width.toFloat(), height.toFloat())
        if (strip) canvas.drawRect(rect, background) else canvas.drawRoundRect(rect, 6 * density, 6 * density, background)
        var baseline = padding - textPaint.fontMetrics.ascent
        drawn.forEach { (line, source) ->
            textPaint.color = if (source == 0) firstLineColor else TEXT
            canvas.drawText(line, padding, baseline, textPaint)
            baseline += lineHeight
        }
        if (showsGraph) graph?.let { drawGraph(canvas, it, top = padding + drawn.size * lineHeight + graphGap) }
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
        /** Fits the longest overlay line (about 48 characters) at [TEXT_SP]. */
        const val MIN_WIDTH_DP = 320
        const val TEXT_SP = 10.5f
        const val MIN_TEXT_SP = 8f
        val TEXT = Color.rgb(0xEE, 0xEE, 0xEE)
        val GOOD = Color.rgb(0x6C, 0xE0, 0x7A)
        val FAIR = Color.rgb(0xF2, 0xC9, 0x4C)
        val POOR = Color.rgb(0xFF, 0x6B, 0x6B)
        val GUIDE = Color.argb(0x90, 0xFF, 0xFF, 0xFF)
        val PANEL_BACKGROUND = Color.argb(0x99, 0, 0, 0)
        val STRIP_BACKGROUND = Color.rgb(0x1E, 0x1E, 0x24)
    }
}
