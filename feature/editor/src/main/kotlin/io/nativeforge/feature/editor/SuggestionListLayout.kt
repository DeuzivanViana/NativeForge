package io.nativeforge.feature.editor

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.ListView
import android.widget.ProgressBar
import io.github.rosemoe.sora.widget.component.CompletionLayout
import io.github.rosemoe.sora.widget.component.EditorAutoCompletion
import io.github.rosemoe.sora.widget.schemes.EditorColorScheme

/**
 * The window around the suggestions. Unlike sora's own layout, the loading line lies over the top
 * edge instead of above the list, so the rows do not jump while clangd answers.
 */
internal class SuggestionListLayout : CompletionLayout {
    private lateinit var completion: EditorAutoCompletion
    private lateinit var root: FrameLayout
    private lateinit var list: ListView
    private lateinit var progress: ProgressBar
    private val frame = GradientDrawable()

    override fun setEditorCompletion(completion: EditorAutoCompletion) {
        this.completion = completion
    }

    override fun inflate(context: Context): View {
        list = ListView(context).apply {
            divider = null
            dividerHeight = 0
            // Rows draw their own rounded highlight; a square touch ripple would cover it.
            selector = ColorDrawable(Color.TRANSPARENT)
            overScrollMode = View.OVER_SCROLL_NEVER
            isVerticalScrollBarEnabled = false
            setOnItemClickListener { _, _, position, _ -> completion.select(position) }
        }
        progress = ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal).apply {
            isIndeterminate = true
            visibility = View.GONE
        }
        frame.cornerRadius = context.dp(CORNER_DP).toFloat()
        root = FrameLayout(context).apply {
            background = frame
            clipToOutline = true
            addView(list, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
            addView(progress, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, context.dp(LOADING_DP), Gravity.TOP))
        }
        return root
    }

    override fun onApplyColorScheme(colorScheme: EditorColorScheme) {
        frame.setColor(colorScheme.getColor(EditorColorScheme.COMPLETION_WND_BACKGROUND))
        frame.setStroke(root.context.dp(1f), colorScheme.getColor(EditorColorScheme.COMPLETION_WND_CORNER))
        progress.indeterminateTintList = ColorStateList.valueOf(colorScheme.getColor(EditorColorScheme.COMPLETION_WND_TEXT_MATCHED))
    }

    override fun getCompletionList(): ListView = list

    override fun setLoading(loading: Boolean) {
        progress.visibility = if (loading) View.VISIBLE else View.GONE
    }

    override fun ensureListPositionVisible(position: Int, incrementPixels: Int) {
        list.post {
            when {
                // Sora asks for this to scroll a new list back to its top.
                position == 0 -> list.setSelectionFromTop(0, 0)
                position <= list.firstVisiblePosition -> list.setSelectionFromTop(position, 0)
                position >= list.lastVisiblePosition -> list.setSelectionFromTop(position, list.height - incrementPixels)
            }
        }
    }

    private companion object {
        const val CORNER_DP = 10f
        const val LOADING_DP = 2f
    }
}
