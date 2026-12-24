package io.nativeforge.core.common.color

import kotlin.math.pow
import kotlin.math.roundToInt

/** Colour math on packed ARGB ints (WCAG 2 relative luminance and contrast ratio). */
object Contrast {

    /** Relative luminance of the colour's RGB (alpha ignored), 0 (black) to 1 (white). */
    fun luminance(argb: Int): Double {
        fun channel(shift: Int): Double {
            val c = ((argb ushr shift) and 0xFF) / 255.0
            return if (c <= 0.03928) c / 12.92 else ((c + 0.055) / 1.055).pow(2.4)
        }
        return 0.2126 * channel(16) + 0.7152 * channel(8) + 0.0722 * channel(0)
    }

    /** WCAG contrast ratio of two opaque colours, 1 (same) to 21 (black on white). */
    fun ratio(a: Int, b: Int): Double {
        val la = luminance(a)
        val lb = luminance(b)
        return (maxOf(la, lb) + 0.05) / (minOf(la, lb) + 0.05)
    }

    /** [top] drawn over the opaque [bottom], as a translucent view background is. */
    fun over(top: Int, bottom: Int): Int {
        val alpha = (top ushr 24) / 255.0
        fun channel(shift: Int): Int {
            val t = (top ushr shift) and 0xFF
            val b = (bottom ushr shift) and 0xFF
            return (t * alpha + b * (1 - alpha)).roundToInt().coerceIn(0, 255)
        }
        return (0xFF shl 24) or (channel(16) shl 16) or (channel(8) shl 8) or channel(0)
    }

    /** [from] moved [amount] (0 to 1) of the way towards [to]; opaque. */
    fun mix(from: Int, to: Int, amount: Double): Int = over(((amount * 255).roundToInt().coerceIn(0, 255) shl 24) or (to and 0xFFFFFF), from or (0xFF shl 24))

    /** Black or white, whichever reads better on [background]. */
    fun blackOrWhite(background: Int): Int =
        if (ratio(BLACK, background) >= ratio(WHITE, background)) BLACK else WHITE

    const val BLACK = 0xFF000000.toInt()
    const val WHITE = 0xFFFFFFFF.toInt()
}

/** Colours of the editor's completion list, as the editor's colour scheme holds them. */
data class PopupColors(
    val background: Int,
    val text: Int,
    /** The detail next to a suggestion (its type). */
    val secondaryText: Int,
    /** Background of the highlighted suggestion (the one Enter inserts). */
    val currentRow: Int,
    /** The letters of a suggestion that match what was typed. */
    val matchedText: Int,
)

/**
 * Makes the editor's floating windows readable with any editor theme.
 *
 * A theme can leave the completion colours out (sora then uses fixed defaults, such as a light
 * grey highlighted row on a dark theme) or set colours that clash. Colours the theme set that
 * are readable are kept; the others are derived from the theme's own background and foreground.
 */
object PopupPalette {
    /** Text on the list and on the highlighted row (WCAG AA for normal text). */
    const val TEXT_CONTRAST = 4.5

    /** Smaller detail and matched letters, still read at a glance. */
    const val DETAIL_CONTRAST = 3.0

    /** The highlighted row must stand out from the rest of the list. */
    const val ROW_CONTRAST = 1.2

    private val ROW_MIX = listOf(0.16, 0.22, 0.12, 0.30)

    /** How far a derived list background moves from the editor's towards its text. */
    private const val LIST_SHADE = 0.06

    /**
     * Readable completion colours. With [themedBackground] false (the theme has no colour for
     * the list, so [theme] holds the editor's grey default), the list takes a shade of the
     * editor's own background instead.
     */
    fun resolve(
        editorBackground: Int,
        editorForeground: Int,
        accent: Int,
        theme: PopupColors,
        themedBackground: Boolean = true,
    ): PopupColors {
        val base = Contrast.over(editorBackground, Contrast.BLACK)
        val foreground = Contrast.over(editorForeground, base)
            .let { if (Contrast.ratio(it, base) >= TEXT_CONTRAST) it else Contrast.blackOrWhite(base) }

        // The list background stays unless no text colour can be read on it (a mid grey): then
        // one close to the editor's own background is used.
        var background = if (themedBackground) theme.background else Contrast.mix(base, foreground, LIST_SHADE)
        var drawnBackground = Contrast.over(background, base)
        if (maxOf(Contrast.ratio(Contrast.BLACK, drawnBackground), Contrast.ratio(Contrast.WHITE, drawnBackground)) < 7.0 &&
            !readable(theme.text, drawnBackground) && !readable(foreground, drawnBackground)
        ) {
            background = Contrast.mix(base, foreground, LIST_SHADE)
            drawnBackground = background
        }

        // The first readable text colour that also leaves room for a visible highlighted row.
        val texts = listOf(theme.text, foreground, Contrast.blackOrWhite(drawnBackground)).filter { readable(it, drawnBackground) }
        var text = texts.firstOrNull() ?: Contrast.blackOrWhite(drawnBackground)
        var currentRow = Contrast.mix(drawnBackground, Contrast.over(text, drawnBackground), ROW_MIX.first())
        search@ for (candidate in texts) {
            val drawn = Contrast.over(candidate, drawnBackground)
            val rows = listOf(theme.currentRow) + ROW_MIX.map { Contrast.mix(drawnBackground, drawn, it) }
            for (row in rows) {
                if (rowFits(Contrast.over(row, drawnBackground), drawnBackground, drawn)) {
                    text = candidate
                    currentRow = row
                    break@search
                }
            }
        }
        val drawnText = Contrast.over(text, drawnBackground)
        val drawnRow = Contrast.over(currentRow, drawnBackground)

        fun detail(vararg candidates: Int): Int = candidates.firstOrNull { detailFits(it, drawnBackground, drawnRow) } ?: text

        return PopupColors(
            background = background,
            text = text,
            secondaryText = detail(theme.secondaryText, Contrast.mix(drawnText, drawnBackground, 0.25)),
            currentRow = currentRow,
            matchedText = detail(theme.matchedText, accent),
        )
    }

    private fun readable(color: Int, background: Int): Boolean =
        Contrast.ratio(Contrast.over(color, background), background) >= TEXT_CONTRAST

    /**
     * A tooltip's background and text (diagnostics, text actions): kept when readable, the text
     * alone replaced when only it fails, both taken from the completion list otherwise.
     */
    fun readablePair(background: Int, text: Int, list: PopupColors): Pair<Int, Int> {
        val listBackground = list.background
        val bg = Contrast.over(background, Contrast.over(listBackground, Contrast.BLACK))
        if (Contrast.ratio(Contrast.over(text, bg), bg) >= TEXT_CONTRAST) return background to text
        if (Contrast.ratio(Contrast.over(list.text, bg), bg) >= TEXT_CONTRAST) return background to list.text
        return list.background to list.text
    }

    /**
     * [hue] moved towards black or white only as far as needed to be read on all [backgrounds]:
     * one set of icon colours then works on dark and light themes.
     */
    fun readableHue(hue: Int, vararg backgrounds: Int): Int {
        val target = Contrast.blackOrWhite(backgrounds.first())
        return (0..HUE_STEPS).map { Contrast.mix(hue, target, it.toDouble() / HUE_STEPS) }
            .firstOrNull { color -> backgrounds.all { Contrast.ratio(color, it) >= TEXT_CONTRAST } } ?: target
    }

    private const val HUE_STEPS = 10

    private fun rowFits(row: Int, background: Int, text: Int): Boolean =
        Contrast.ratio(text, row) >= TEXT_CONTRAST && Contrast.ratio(row, background) >= ROW_CONTRAST

    private fun detailFits(color: Int, background: Int, row: Int): Boolean =
        Contrast.ratio(Contrast.over(color, background), background) >= DETAIL_CONTRAST &&
            Contrast.ratio(Contrast.over(color, row), row) >= DETAIL_CONTRAST
}
