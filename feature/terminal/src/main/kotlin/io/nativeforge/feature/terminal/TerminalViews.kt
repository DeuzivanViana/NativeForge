package io.nativeforge.feature.terminal

import android.graphics.Color
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.util.TypedValue
import android.view.View

/** Colors of the terminal's own bars (extra keys, session tabs); the terminal itself is black. */
internal object TerminalColors {
    val TEXT = Color.rgb(0xE6, 0xE6, 0xE6)
    val DIM_TEXT = Color.rgb(0x8A, 0x8F, 0x99)
    val SELECTED = Color.rgb(0x3A, 0x3F, 0x4A)
    val BAR = Color.rgb(0x12, 0x14, 0x18)
}

internal fun View.dp(value: Int): Int = (value * resources.displayMetrics.density).toInt()

internal fun View.rippleBackground(): Drawable? = TypedValue().let { value ->
    context.theme.resolveAttribute(android.R.attr.selectableItemBackground, value, true)
    context.getDrawable(value.resourceId)
}

internal fun View.roundedBackground(color: Int): Drawable = GradientDrawable().apply {
    cornerRadius = dp(8).toFloat()
    setColor(color)
}
