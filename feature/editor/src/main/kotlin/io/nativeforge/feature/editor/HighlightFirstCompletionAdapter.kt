package io.nativeforge.feature.editor

import android.view.View
import android.view.ViewGroup
import io.github.rosemoe.sora.lang.completion.CompletionItem
import io.github.rosemoe.sora.widget.component.DefaultCompletionItemAdapter
import io.github.rosemoe.sora.widget.component.EditorAutoCompletion
import io.github.rosemoe.sora.widget.component.EditorCompletionAdapter

/**
 * Sora's completion rows, with the first suggestion selected as soon as a new list shows when
 * [enabled] says so ("Enter accepts suggestion" in Settings, issue #54).
 *
 * Sora selects the first row by itself only with a hardware keyboard. On a phone keyboard every
 * row stays grey, so the user cannot see which suggestion Enter would insert. Selecting it for
 * real (not only drawing it highlighted) keeps the arrow keys and the toolbar's Tab in step.
 * [DefaultCompletionItemAdapter] is final, so this wraps it.
 */
internal class HighlightFirstCompletionAdapter(
    private val enabled: () -> Boolean,
) : EditorCompletionAdapter() {

    private val rows = DefaultCompletionItemAdapter()

    override fun attachValues(window: EditorAutoCompletion, items: MutableList<CompletionItem>) {
        super.attachValues(window, items)
        rows.attachValues(window, items)
        // Called when a new list is attached, before the window shows it; a row the user already
        // picked with the arrow keys stays picked.
        if (enabled() && items.isNotEmpty() && window.currentPosition == -1) {
            runCatching { window.moveDown() }
        }
    }

    override fun getItemHeight(): Int = rows.itemHeight

    override fun getView(position: Int, convertView: View?, parent: ViewGroup?, isCurrentCursorPosition: Boolean): View =
        rows.getView(position, convertView, parent, isCurrentCursorPosition)
}
