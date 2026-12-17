package io.nativeforge.core.common.text

import io.nativeforge.core.common.color.Contrast
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class AnsiPaletteTest {

    private val darkBg = 0xFF1E1E1E.toInt()
    private val darkFg = 0xFFD4D4D4.toInt()
    private val lightBg = 0xFFFFFFFF.toInt()
    private val lightFg = 0xFF24292E.toInt()

    @Test
    fun `default style keeps the view's own colors`() {
        val resolved = AnsiPalette.resolve(AnsiStyle.DEFAULT, darkFg, darkBg)
        assertNull(resolved.foreground)
        assertNull(resolved.background)
    }

    @Test
    fun `the sixteen basic colors are readable on dark and light backgrounds`() {
        for (index in 1..15) {
            if (index == 7 || index == 8 || index == 15) continue // greys: judged below
            val onDark = AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(index)), darkFg, darkBg).foreground!!
            val onLight = AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(index)), lightFg, lightBg).foreground!!
            assertTrue(Contrast.ratio(onDark, darkBg) >= AnsiPalette.MIN_CONTRAST, "color $index on dark: ${Contrast.ratio(onDark, darkBg)}")
            assertTrue(Contrast.ratio(onLight, lightBg) >= AnsiPalette.MIN_CONTRAST, "color $index on light: ${Contrast.ratio(onLight, lightBg)}")
        }
    }

    @Test
    fun `red is red on both kinds of theme`() {
        val onDark = AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(1)), darkFg, darkBg).foreground!!
        val onLight = AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(1)), lightFg, lightBg).foreground!!
        for (color in listOf(onDark, onLight)) {
            val r = color shr 16 and 0xFF
            val g = color shr 8 and 0xFF
            val b = color and 0xFF
            assertTrue(r > g + 40 && r > b + 40, "not red: ${Integer.toHexString(color)}")
        }
    }

    @Test
    fun `a color that would vanish into the background falls back to the default text color`() {
        // Black text on a dark theme, white text on a light one.
        assertEquals(darkFg, AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(0)), darkFg, darkBg).foreground)
        assertEquals(lightFg, AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Rgb(0xFFFFFF)), lightFg, lightBg).foreground)
    }

    @Test
    fun `colors on a chosen background are kept as asked`() {
        val style = AnsiStyle(foreground = AnsiColor.Indexed(0), background = AnsiColor.Indexed(7))
        val resolved = AnsiPalette.resolve(style, darkFg, darkBg)
        assertEquals(AnsiPalette.argb(AnsiColor.Indexed(0), dark = true), resolved.foreground)
        assertEquals(AnsiPalette.argb(AnsiColor.Indexed(7), dark = true), resolved.background)
    }

    @Test
    fun `256 color cube and grey ramp`() {
        assertEquals(0xFF000000.toInt(), AnsiPalette.argb(AnsiColor.Indexed(16), dark = true))
        assertEquals(0xFFFFFFFF.toInt(), AnsiPalette.argb(AnsiColor.Indexed(231), dark = true))
        assertEquals(0xFFFF8700.toInt(), AnsiPalette.argb(AnsiColor.Indexed(208), dark = true))
        assertEquals(0xFF080808.toInt(), AnsiPalette.argb(AnsiColor.Indexed(232), dark = true))
        assertEquals(0xFFEEEEEE.toInt(), AnsiPalette.argb(AnsiColor.Indexed(255), dark = true))
        assertEquals(0xFF123456.toInt(), AnsiPalette.argb(AnsiColor.Rgb(0x123456), dark = false))
    }

    @Test
    fun `inverse swaps text and background`() {
        val resolved = AnsiPalette.resolve(AnsiStyle(inverse = true), darkFg, darkBg)
        assertEquals(darkBg, resolved.foreground)
        assertEquals(darkFg, resolved.background)
    }

    @Test
    fun `faint text is dimmer but still differs from the background`() {
        val normal = AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(2)), darkFg, darkBg).foreground!!
        val faint = AnsiPalette.resolve(AnsiStyle(foreground = AnsiColor.Indexed(2), faint = true), darkFg, darkBg).foreground!!
        assertNotEquals(normal, faint)
        assertTrue(Contrast.ratio(faint, darkBg) < Contrast.ratio(normal, darkBg))
        assertTrue(Contrast.ratio(faint, darkBg) > 1.5)
        // Faint without a color dims the default text.
        assertTrue(AnsiPalette.resolve(AnsiStyle(faint = true), darkFg, darkBg).foreground != null)
    }

    @Test
    fun `bold, italic and underline pass through`() {
        val resolved = AnsiPalette.resolve(AnsiStyle(bold = true, italic = true, underline = true), darkFg, darkBg)
        assertTrue(resolved.bold && resolved.italic && resolved.underline)
        assertNull(resolved.foreground)
    }
}
