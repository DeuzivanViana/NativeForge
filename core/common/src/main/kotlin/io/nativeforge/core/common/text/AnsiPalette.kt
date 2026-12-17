package io.nativeforge.core.common.text

import io.nativeforge.core.common.color.Contrast

/** An [AnsiStyle] in the view's colors: ARGB values, null where the view's own color applies. */
data class ResolvedAnsiStyle(
    val foreground: Int?,
    val background: Int?,
    val bold: Boolean,
    val italic: Boolean,
    val underline: Boolean,
)

/**
 * Turns [AnsiStyle]s into colors for the output panel. The sixteen basic colors come in a set
 * for dark themes and one for light themes, both readable on the theme's background; 256-color
 * indexes and RGB follow xterm. A color that would be unreadable on the theme's background
 * (black text on a dark theme) falls back to the default text color, unless the program also
 * chose a background for it.
 */
object AnsiPalette {
    /** Minimum contrast between colored text and the panel's background. */
    const val MIN_CONTRAST = 3.0

    private const val FAINT_AMOUNT = 0.4

    // VS Code's dark terminal colors.
    private val DARK = intArrayOf(
        0x000000, 0xCD3131, 0x0DBC79, 0xE5E510, 0x2472C8, 0xBC3FBC, 0x11A8CD, 0xE5E5E5,
        0x666666, 0xF14C4C, 0x23D18B, 0xF5F543, 0x3B8EEA, 0xD670D6, 0x29B8DB, 0xFFFFFF,
    )

    // Darker shades for light backgrounds (VS Code's light set, with yellow, green and cyan deepened to stay readable on white).
    private val LIGHT = intArrayOf(
        0x000000, 0xCD3131, 0x007A00, 0x7F6A00, 0x0451A5, 0xBC05BC, 0x00788F, 0x555555,
        0x666666, 0xC4160B, 0x0B8A16, 0x8A7400, 0x1260C8, 0xA813A8, 0x07809B, 0xA5A5A5,
    )

    private val CUBE_LEVELS = intArrayOf(0, 95, 135, 175, 215, 255)

    fun isDark(background: Int): Boolean = Contrast.luminance(background) < 0.4

    /** The opaque ARGB value of [color], for a dark or light theme. */
    fun argb(color: AnsiColor, dark: Boolean): Int {
        val rgb = when (color) {
            is AnsiColor.Rgb -> color.rgb
            is AnsiColor.Indexed -> {
                val i = color.index
                when {
                    i < 16 -> (if (dark) DARK else LIGHT)[i]
                    i < 232 -> {
                        val c = i - 16
                        (CUBE_LEVELS[c / 36] shl 16) or (CUBE_LEVELS[c / 6 % 6] shl 8) or CUBE_LEVELS[c % 6]
                    }
                    else -> {
                        val level = 8 + (i - 232) * 10
                        (level shl 16) or (level shl 8) or level
                    }
                }
            }
        }
        return rgb or (0xFF shl 24)
    }

    /** [style] in colors, given the panel's default text color and background. */
    fun resolve(style: AnsiStyle, defaultForeground: Int, background: Int): ResolvedAnsiStyle {
        val dark = isDark(background)
        var fg = style.foreground?.let { argb(it, dark) }
        var bg = style.background?.let { argb(it, dark) }
        if (fg != null && bg == null && Contrast.ratio(fg, background) < MIN_CONTRAST) fg = defaultForeground
        if (style.inverse) {
            val newFg = bg ?: background
            bg = fg ?: defaultForeground
            fg = newFg
        }
        if (style.faint) fg = Contrast.mix(fg ?: defaultForeground, bg ?: background, FAINT_AMOUNT)
        return ResolvedAnsiStyle(fg, bg, style.bold, style.italic, style.underline)
    }
}
