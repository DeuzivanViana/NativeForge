package io.nativeforge.core.common.color

/** Colours of a scroll bar's thumb, both opaque. */
data class ScrollBarColors(val thumb: Int, val pressed: Int)

/**
 * Scroll bar colours for any theme, derived from the background the bar is drawn on: a dark
 * grey on dark themes and a light one on light themes, tinted like the theme's own text.
 */
object ScrollBarPalette {
    /** Enough to find the bar without it drawing attention away from the code. */
    const val THUMB_CONTRAST = 1.7

    /** While dragged (WCAG AA for controls). */
    const val PRESSED_CONTRAST = 3.0

    private const val STEPS = 50

    fun resolve(background: Int, foreground: Int): ScrollBarColors {
        val opaque = background or (0xFF shl 24)
        return ScrollBarColors(shade(opaque, foreground, THUMB_CONTRAST), shade(opaque, foreground, PRESSED_CONTRAST))
    }

    /** [background] moved towards [foreground] (black or white when that is too close) only until it reaches [contrast]. */
    private fun shade(background: Int, foreground: Int, contrast: Double): Int {
        val limit = Contrast.blackOrWhite(background)
        return sequenceOf(foreground, limit)
            .flatMap { target -> (1..STEPS).asSequence().map { Contrast.mix(background, target, it.toDouble() / STEPS) } }
            .firstOrNull { Contrast.ratio(it, background) >= contrast } ?: limit
    }
}
