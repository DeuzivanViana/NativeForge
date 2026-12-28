package io.nativeforge.feature.editor

import android.content.Context
import io.github.rosemoe.sora.widget.CodeEditor
import io.github.rosemoe.sora.widget.schemes.EditorColorScheme
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.common.text.PairTyping
import io.nativeforge.core.ui.component.ThinScrollBarDrawable

/**
 * Sora's editor with a Backspace that undoes one Tab in a line's indentation or an empty pair of
 * brackets, and closing brackets and quotes that go over the ones it inserted ([PairTyping]),
 * and thin scroll bars.
 */
internal class IndentingCodeEditor(context: Context) : CodeEditor(context) {
    init {
        // Sora would delete a whole line that holds only indentation, instead of one step of it.
        props.deleteEmptyLineFast = false
        // Sora's own bars are 10 dp wide blocks; that width stays as the area that can be dragged.
        setVerticalScrollbarThumbDrawable(scrollBar(vertical = true))
        setHorizontalScrollbarThumbDrawable(scrollBar(vertical = false))
    }

    private fun scrollBar(vertical: Boolean) = ThinScrollBarDrawable(vertical, resources.displayMetrics.density) { pressed ->
        colorScheme.getColor(if (pressed) EditorColorScheme.SCROLL_BAR_THUMB_PRESSED else EditorColorScheme.SCROLL_BAR_THUMB)
    }

    /** Backspace from phone and hardware keyboards; with a selection, also its deletion. */
    override fun deleteText() {
        val cursor = cursor
        if (!cursor.isSelected) {
            val line = cursor.leftLine
            val column = cursor.leftColumn
            val content = text.getLineString(line)
            if (props.symbolPairAutoCompletion && PairTyping.isEmptyPair(content, column)) {
                text.delete(line, column - 1, line, column + 1)
                return
            }
            val length = Indent(tabWidth).backspaceLength(content, column)
            if (length > 1) {
                text.delete(line, column - length, line, column)
                return
            }
        }
        super.deleteText()
    }

    /** Every key typed on a phone or hardware keyboard ends up here. */
    override fun commitText(text: CharSequence, applyAutoIndent: Boolean, applySymbolCompletion: Boolean) {
        val cursor = cursor
        if (applySymbolCompletion && props.symbolPairAutoCompletion && text.length == 1 && !cursor.isSelected) {
            val line = cursor.leftLine
            val column = cursor.leftColumn
            if (PairTyping.typesOver(this.text.getLineString(line), column, text[0])) {
                setSelection(line, column + 1)
                return
            }
        }
        super.commitText(text, applyAutoIndent, applySymbolCompletion)
    }
}
