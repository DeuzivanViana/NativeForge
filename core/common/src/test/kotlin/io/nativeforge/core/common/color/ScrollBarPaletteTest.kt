package io.nativeforge.core.common.color

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class ScrollBarPaletteTest {
    private val oneDark = ScrollBarPalette.resolve(background = 0xFF282C34.toInt(), foreground = 0xFFABB2BF.toInt())
    private val white = ScrollBarPalette.resolve(background = Contrast.WHITE, foreground = 0xFF333333.toInt())

    @Test
    fun `the bar is dark on a dark theme and light on a light one`() {
        assertTrue(Contrast.luminance(oneDark.thumb) < 0.2)
        assertTrue(Contrast.luminance(white.thumb) > 0.4)
    }

    @Test
    fun `the bar is quiet but visible, and stands out while it is dragged`() {
        listOf(oneDark to 0xFF282C34.toInt(), white to Contrast.WHITE).forEach { (colors, background) ->
            assertTrue(Contrast.ratio(colors.thumb, background) in ScrollBarPalette.THUMB_CONTRAST..2.2)
            assertTrue(Contrast.ratio(colors.pressed, background) >= ScrollBarPalette.PRESSED_CONTRAST)
        }
    }

    @Test
    fun `a foreground that hides in the background still gives a visible bar`() {
        val colors = ScrollBarPalette.resolve(background = Contrast.BLACK, foreground = 0xFF050505.toInt())
        assertTrue(Contrast.ratio(colors.thumb, Contrast.BLACK) >= ScrollBarPalette.THUMB_CONTRAST)
        assertTrue(Contrast.ratio(colors.pressed, Contrast.BLACK) >= ScrollBarPalette.PRESSED_CONTRAST)
    }

    @Test
    fun `colors are opaque even when the theme's are not`() {
        val colors = ScrollBarPalette.resolve(background = 0x00282C34, foreground = 0x80ABB2BF.toInt())
        assertEquals(0xFF, colors.thumb ushr 24)
        assertEquals(0xFF, colors.pressed ushr 24)
    }
}
