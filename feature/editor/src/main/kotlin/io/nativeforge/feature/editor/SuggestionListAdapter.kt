package io.nativeforge.feature.editor

import android.content.Context
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.text.Spannable
import android.text.SpannableString
import android.text.TextUtils
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.TextView
import io.github.rosemoe.sora.lang.completion.CompletionItem
import io.github.rosemoe.sora.lang.completion.CompletionItemKind
import io.github.rosemoe.sora.widget.component.EditorAutoCompletion
import io.github.rosemoe.sora.widget.component.EditorCompletionAdapter
import io.github.rosemoe.sora.widget.schemes.EditorColorScheme
import io.nativeforge.core.common.color.Contrast
import io.nativeforge.core.common.color.PopupPalette
import io.nativeforge.core.lsp.CompletionDisplay
import io.nativeforge.core.lsp.CompletionTriggers

/**
 * The rows of the suggestion list: one line each, like the code they insert. A small letter tile
 * tells the kind, the name stands out with the typed letters coloured, its parameters are dimmed
 * and the type sits at the right (or the header, when accepting the suggestion adds an `#include`).
 *
 * Rows have a fixed height because sora sizes the window as [getItemHeight] times the row count.
 *
 * The first suggestion is selected as soon as a new list shows when [selectFirst] says so ("Enter
 * accepts suggestion" in Settings, issue #54). Sora does that only with a hardware keyboard, so on
 * a phone the user could not see what Enter would insert. Selecting it for real (not only drawing
 * it highlighted) keeps the arrow keys and the toolbar's Tab in step.
 */
internal class SuggestionListAdapter(
    private val selectFirst: () -> Boolean,
) : EditorCompletionAdapter() {

    /** The word being completed when the list arrived, for the coloured letters. */
    private var typed = ""

    override fun attachValues(window: EditorAutoCompletion, items: MutableList<CompletionItem>) {
        super.attachValues(window, items)
        typed = runCatching {
            val caret = window.editor.cursor.left()
            val line = window.editor.text.getLine(caret.line)
            line.substring(CompletionTriggers.wordStart(line, caret.column), caret.column)
        }.getOrDefault("")
        // Called when a new list is attached, before the window shows it; a row the user already
        // picked with the arrow keys stays picked.
        if (selectFirst() && items.isNotEmpty() && window.currentPosition == -1) {
            runCatching { window.moveDown() }
        }
    }

    override fun getItemHeight(): Int = context.dp(ROW_HEIGHT_DP)

    override fun getView(position: Int, convertView: View?, parent: ViewGroup?, isCurrentCursorPosition: Boolean): View {
        val row = convertView as? SuggestionRow ?: SuggestionRow(context, itemHeight)
        val item = getItem(position)
        val display = (item as? LspEditorCompletionItem)?.display
            ?: CompletionDisplay(item.label.toString(), signature = "", type = null, addsInclude = null)
        row.show(display, item.kind, typed, isCurrentCursorPosition, colorScheme)
        return row
    }

    private companion object {
        /** Shows five rows and half of a sixth in sora's 200 dp list, so it reads as scrollable. */
        const val ROW_HEIGHT_DP = 36f
    }
}

private class SuggestionRow(context: Context, height: Int) : LinearLayout(context) {
    private val badgeShape = GradientDrawable().apply { cornerRadius = context.dp(5f).toFloat() }
    private val selection = GradientDrawable().apply { cornerRadius = context.dp(7f).toFloat() }

    private val badge = text(12f).apply {
        gravity = Gravity.CENTER
        background = badgeShape
        setTypeface(Typeface.MONOSPACE, Typeface.BOLD)
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }
    private val label = text(14f)
    private val type = text(12f).apply { gravity = Gravity.END }

    init {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = height
        layoutParams = ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, height)
        // Before the padding: a view takes over the insets of its background as padding.
        background = InsetDrawable(selection, context.dp(4f), context.dp(2f), context.dp(4f), context.dp(2f))
        setPadding(context.dp(12f), 0, context.dp(14f), 0)
        addView(badge, LayoutParams(context.dp(20f), context.dp(20f)))
        addView(label, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f).apply { marginStart = context.dp(10f) })
        addView(type, LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { marginStart = context.dp(10f) })
        type.maxWidth = context.dp(120f)
    }

    private fun text(sizeSp: Float) = TextView(context).apply {
        typeface = Typeface.MONOSPACE
        setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        includeFontPadding = false
        maxLines = 1
        ellipsize = TextUtils.TruncateAt.END
    }

    fun show(display: CompletionDisplay, kind: CompletionItemKind?, typed: String, selected: Boolean, colors: EditorColorScheme) {
        val list = Contrast.over(colors.getColor(EditorColorScheme.COMPLETION_WND_BACKGROUND), colors.getColor(EditorColorScheme.WHOLE_BACKGROUND))
        val current = Contrast.over(colors.getColor(EditorColorScheme.COMPLETION_WND_ITEM_CURRENT), list)
        val secondary = colors.getColor(EditorColorScheme.COMPLETION_WND_TEXT_SECONDARY)
        val primary = colors.getColor(EditorColorScheme.COMPLETION_WND_TEXT_PRIMARY)
        val surface = if (selected) current else list

        val look = KindLook.of(kind)
        val tile = Contrast.mix(surface, look.hue, TILE_TINT)
        badge.text = look.letter
        badge.setTextColor(PopupPalette.readableHue(look.hue, tile))
        badgeShape.setColor(tile)

        val shown = SpannableString(display.name + display.signature)
        CompletionDisplay.matches(display.name, typed).forEach { range ->
            shown.setSpan(ForegroundColorSpan(colors.getColor(EditorColorScheme.COMPLETION_WND_TEXT_MATCHED)), range.first, range.last + 1, Spannable.SPAN_EXCLUSIVE_EXCLUSIVE)
            shown.setSpan(StyleSpan(Typeface.BOLD), range.first, range.last + 1, Spannable.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        val dimmed = dim(primary, secondary, surface)
        if (display.signature.isNotEmpty()) {
            shown.setSpan(ForegroundColorSpan(dimmed), display.name.length, shown.length, Spannable.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        label.text = shown
        label.setTextColor(primary)

        val side = display.addsInclude?.let { "+ $it" } ?: display.type
        type.visibility = if (side == null) View.GONE else View.VISIBLE
        type.text = side
        type.setTextColor(dimmed)

        selection.setColor(if (selected) current else Color.TRANSPARENT)
    }

    /** The theme's detail colour, or a softer shade of the text where the theme uses one colour for both. */
    private fun dim(primary: Int, secondary: Int, surface: Int): Int {
        if (secondary != primary) return secondary
        val softer = Contrast.mix(Contrast.over(primary, surface), surface, DIM)
        return if (Contrast.ratio(softer, surface) >= PopupPalette.TEXT_CONTRAST) softer else primary
    }

    private companion object {
        const val TILE_TINT = 0.18
        const val DIM = 0.35
    }
}

/** Letter and colour of a suggestion's kind. */
private enum class KindLook(val letter: String, val hue: Int) {
    FUNCTION("f", 0xFF61AFEF.toInt()),
    TYPE("T", 0xFFE5C07B.toInt()),
    VARIABLE("v", 0xFFE06C75.toInt()),
    CONSTANT("c", 0xFFD19A66.toInt()),
    KEYWORD("k", 0xFFC678DD.toInt()),
    MODULE("n", 0xFF56B6C2.toInt()),
    FILE("h", 0xFF98C379.toInt()),
    TEXT("a", 0xFF8A93A2.toInt()),
    ;

    companion object {
        fun of(kind: CompletionItemKind?): KindLook = when (kind) {
            CompletionItemKind.Method, CompletionItemKind.Function, CompletionItemKind.Constructor, CompletionItemKind.Operator -> FUNCTION
            CompletionItemKind.Class, CompletionItemKind.Struct, CompletionItemKind.Interface, CompletionItemKind.Enum,
            CompletionItemKind.TypeParameter,
            -> TYPE
            CompletionItemKind.Variable, CompletionItemKind.Field, CompletionItemKind.Property -> VARIABLE
            CompletionItemKind.Constant, CompletionItemKind.EnumMember, CompletionItemKind.Value -> CONSTANT
            CompletionItemKind.Keyword, CompletionItemKind.Snippet -> KEYWORD
            CompletionItemKind.Module -> MODULE
            CompletionItemKind.File, CompletionItemKind.Folder -> FILE
            else -> TEXT
        }
    }
}

internal fun Context.dp(value: Float): Int =
    TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value, resources.displayMetrics).toInt()
