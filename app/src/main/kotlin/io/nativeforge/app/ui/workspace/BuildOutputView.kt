package io.nativeforge.app.ui.workspace

import android.graphics.Typeface
import android.os.Build
import android.text.Editable
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.style.BackgroundColorSpan
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.text.style.UnderlineSpan
import android.util.TypedValue
import android.view.View
import android.view.ViewGroup
import android.widget.ScrollView
import android.widget.TextView
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.viewinterop.AndroidView
import io.nativeforge.core.common.color.Contrast
import io.nativeforge.core.common.color.ScrollBarPalette
import io.nativeforge.core.common.text.AnsiPalette
import io.nativeforge.core.common.text.AnsiStyle
import io.nativeforge.core.ui.component.ThinScrollBarDrawable
import io.nativeforge.core.ui.theme.CodeTextStyle
import kotlin.math.roundToInt

/**
 * Selectable build output. Uses a platform [TextView] in a [ScrollView] instead of a Compose
 * `SelectionContainer` around a `LazyColumn`: lazy items scrolled off screen are disposed while
 * they are still part of the selection, and dragging a multi-line selection while scrolling
 * crashed the app. One TextView keeps the whole text, so the selection can span any number of
 * lines, survives scrolling and keeps working while the build appends output.
 */
@Composable
fun BuildOutputView(
    log: List<LogLine>,
    textColor: Color,
    errorColor: Color,
    backgroundColor: Color,
    selectionColor: Color,
    modifier: Modifier = Modifier,
) {
    AndroidView(
        modifier = modifier,
        factory = { context ->
            val text = TextView(context).apply {
                typeface = Typeface.MONOSPACE
                setTextSize(TypedValue.COMPLEX_UNIT_SP, CodeTextStyle.fontSize.value)
                setTextIsSelectable(true)
                setText("", TextView.BufferType.EDITABLE)
            }
            ScrollView(context).apply {
                isFillViewport = true
                isVerticalScrollBarEnabled = true
                // The overscroll glow drew a coloured band across the top of the panel.
                overScrollMode = View.OVER_SCROLL_NEVER
                clipToPadding = true
                clipChildren = true
                addView(text, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
                val state = OutputState(text)
                tag = state
                useThinScrollBar(state)
                // The new height is only known after layout, so scroll to the end from there.
                text.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> state.scrollIfPending(this) }
            }
        },
        update = { scroll ->
            (scroll.tag as OutputState).render(
                scroll,
                log,
                OutputColors(textColor.toArgb(), errorColor.toArgb(), backgroundColor.toArgb()),
                selectionColor.toArgb(),
            )
        },
    )
}

/** The colors the output is drawn with; ANSI colors are resolved against them (see [AnsiPalette]). */
private data class OutputColors(val text: Int, val error: Int, val background: Int)

/** The platform's bar has one colour for every theme; before Android 10 only its width can be set here. */
private fun ScrollView.useThinScrollBar(state: OutputState) {
    val density = resources.displayMetrics.density
    scrollBarSize = (ThinScrollBarDrawable.SIZE_DP * density).roundToInt()
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return
    verticalScrollbarThumbDrawable = ThinScrollBarDrawable(vertical = true, density) { pressed ->
        state.scrollBar.let { if (pressed) it.pressed else it.thumb }
    }
}

private class OutputState(val text: TextView) {
    private var shown: List<LogLine> = emptyList()
    private var colors: OutputColors? = null
    var scrollBar = ScrollBarPalette.resolve(Contrast.BLACK, Contrast.WHITE)
        private set
    private var scrollPending = false

    fun scrollIfPending(scroll: ScrollView) {
        if (!scrollPending) return
        scrollPending = false
        scroll.scrollTo(0, text.height)
    }

    fun render(scroll: ScrollView, log: List<LogLine>, colors: OutputColors, selectionColor: Int) {
        if (text.currentTextColor != colors.text) text.setTextColor(colors.text)
        if (text.highlightColor != selectionColor) text.highlightColor = selectionColor
        val colorsChanged = colors != this.colors
        this.colors = colors
        if (colorsChanged) scrollBar = ScrollBarPalette.resolve(colors.background, colors.text)

        val atBottom = !scroll.canScrollVertically(1)
        val update = if (colorsChanged) LogUpdate.Replace else planLogUpdate(shown, log)
        val editable = text.editableText
        when {
            update == LogUpdate.None -> return
            update is LogUpdate.Incremental && editable != null -> {
                // Editing in place keeps the selection spans, so a selection being dragged survives.
                if (update.dropLines > 0) editable.delete(0, charsOfFirstLines(shown, update.dropLines))
                appendLines(editable, update.appended, prependNewline = true)
            }
            else -> {
                val builder = SpannableStringBuilder()
                appendLines(builder, log, prependNewline = false)
                text.setText(builder, TextView.BufferType.EDITABLE)
            }
        }
        shown = log
        // Follow the output like a terminal, unless the user scrolled up or is selecting text.
        if ((atBottom || update == LogUpdate.Replace) && !text.hasSelection()) {
            scrollPending = true
            scroll.post { scrollIfPending(scroll) }
        }
    }

    private fun appendLines(out: Editable, lines: List<LogLine>, prependNewline: Boolean) {
        val colors = colors ?: return
        lines.forEachIndexed { index, line ->
            if (index > 0 || prependNewline) out.append('\n')
            val start = out.length
            out.append(line.text)
            if (line.isError && line.text.isNotEmpty()) {
                out.setSpan(ForegroundColorSpan(colors.error), start, out.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            }
            // Set after the error color, so a tool's own colors are drawn over it.
            for (span in line.spans) addStyle(out, start + span.start, start + span.end, span.style, colors)
        }
    }

    private fun addStyle(out: Editable, start: Int, end: Int, style: AnsiStyle, colors: OutputColors) {
        if (start >= end) return
        val resolved = AnsiPalette.resolve(style, colors.text, colors.background)
        fun set(what: Any) = out.setSpan(what, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        resolved.foreground?.let { set(ForegroundColorSpan(it)) }
        resolved.background?.let { set(BackgroundColorSpan(it)) }
        when {
            resolved.bold && resolved.italic -> set(StyleSpan(Typeface.BOLD_ITALIC))
            resolved.bold -> set(StyleSpan(Typeface.BOLD))
            resolved.italic -> set(StyleSpan(Typeface.ITALIC))
        }
        if (resolved.underline) set(UnderlineSpan())
    }
}
