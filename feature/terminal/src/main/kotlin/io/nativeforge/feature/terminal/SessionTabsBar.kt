package io.nativeforge.feature.terminal

import android.content.Context
import android.graphics.Typeface
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.TextView

/**
 * Row of session tabs above the terminal, with buttons for a new session and the session menu.
 * Tap a tab to switch to it, long-press it for its actions, × closes the selected one. Plain
 * views, like the rest of the terminal.
 */
internal class SessionTabsBar(context: Context, private val listener: Listener) : LinearLayout(context) {

    interface Listener {
        fun onSelectSession(id: Long)
        fun onCloseSession(id: Long)
        fun onSessionActions(id: Long, anchor: View)
        fun onNewSession()
        fun onSessionMenu(anchor: View)
    }

    data class Tab(val id: Long, val label: String, val running: Boolean)

    private val scroll = HorizontalScrollView(context).apply { isHorizontalScrollBarEnabled = false }
    private val strip = LinearLayout(context).apply {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        setPadding(dp(4), 0, dp(4), 0)
    }

    init {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        setBackgroundColor(TerminalColors.BAR)
        scroll.addView(strip, FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT))
        addView(scroll, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        addView(iconButton("+", R.string.terminal_new_session) { listener.onNewSession() })
        addView(iconButton("⋮", R.string.terminal_session_menu) { listener.onSessionMenu(it) })
    }

    fun render(tabs: List<Tab>, selectedId: Long?) {
        strip.removeAllViews()
        var selectedView: View? = null
        tabs.forEach { tab ->
            val view = tabView(tab, selected = tab.id == selectedId)
            strip.addView(view)
            if (tab.id == selectedId) selectedView = view
        }
        selectedView?.let { view -> scroll.post { scroll.smoothScrollTo((view.left - dp(48)).coerceAtLeast(0), 0) } }
    }

    private fun tabView(tab: Tab, selected: Boolean) = LinearLayout(context).apply {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = dp(40)
        setPadding(dp(12), 0, if (selected) dp(4) else dp(12), 0)
        background = if (selected) roundedBackground(TerminalColors.SELECTED) else rippleBackground()
        contentDescription = tab.label
        isSelected = selected
        isClickable = true
        isFocusable = false
        setOnClickListener { listener.onSelectSession(tab.id) }
        setOnLongClickListener { listener.onSessionActions(tab.id, it); true }

        addView(TextView(context).apply {
            text = tab.label
            typeface = Typeface.MONOSPACE
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            // A session whose shell has ended stays until closed, dimmed.
            setTextColor(if (tab.running) TerminalColors.TEXT else TerminalColors.DIM_TEXT)
            maxWidth = dp(160)
            maxLines = 1
            ellipsize = TextUtils.TruncateAt.END
        })
        if (selected) {
            addView(TextView(context).apply {
                text = "×"
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f)
                setTextColor(TerminalColors.DIM_TEXT)
                gravity = Gravity.CENTER
                minWidth = dp(32)
                minHeight = dp(40)
                contentDescription = context.getString(R.string.terminal_close_session)
                background = rippleBackground()
                isClickable = true
                isFocusable = false
                setOnClickListener { listener.onCloseSession(tab.id) }
            })
        }
        layoutParams = LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            marginEnd = dp(2)
        }
    }

    private fun iconButton(label: String, description: Int, onClick: (View) -> Unit) = TextView(context).apply {
        text = label
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f)
        setTextColor(TerminalColors.TEXT)
        gravity = Gravity.CENTER
        minWidth = dp(48)
        minHeight = dp(44)
        contentDescription = context.getString(description)
        background = rippleBackground()
        isClickable = true
        isFocusable = false
        setOnClickListener(onClick)
    }
}
