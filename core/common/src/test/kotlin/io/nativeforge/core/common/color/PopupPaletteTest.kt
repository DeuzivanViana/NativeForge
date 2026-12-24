package io.nativeforge.core.common.color

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class PopupPaletteTest {

    private fun assertReadable(colors: PopupColors, editorBackground: Int) {
        val bg = Contrast.over(colors.background, editorBackground)
        val row = Contrast.over(colors.currentRow, bg)
        val text = Contrast.over(colors.text, bg)
        assertTrue(Contrast.ratio(text, bg) >= PopupPalette.TEXT_CONTRAST, "text on list ${Contrast.ratio(text, bg)}")
        assertTrue(Contrast.ratio(text, row) >= PopupPalette.TEXT_CONTRAST, "text on highlighted row ${Contrast.ratio(text, row)}")
        assertTrue(Contrast.ratio(row, bg) >= PopupPalette.ROW_CONTRAST, "highlighted row visible ${Contrast.ratio(row, bg)}")
        val secondary = Contrast.over(colors.secondaryText, bg)
        assertTrue(Contrast.ratio(secondary, bg) >= PopupPalette.DETAIL_CONTRAST, "detail on list")
        assertTrue(Contrast.ratio(Contrast.over(colors.secondaryText, row), row) >= PopupPalette.DETAIL_CONTRAST, "detail on row")
        val matched = Contrast.over(colors.matchedText, bg)
        assertTrue(Contrast.ratio(matched, bg) >= PopupPalette.DETAIL_CONTRAST, "matched on list")
        assertTrue(Contrast.ratio(Contrast.over(colors.matchedText, row), row) >= PopupPalette.DETAIL_CONTRAST, "matched on row")
    }

    @Test
    fun `contrast ratio follows WCAG`() {
        assertEquals(21.0, Contrast.ratio(0xFF000000.toInt(), 0xFFFFFFFF.toInt()), 0.01)
        assertEquals(1.0, Contrast.ratio(0xFF336699.toInt(), 0xFF336699.toInt()), 0.0001)
        // #777 on white is the classic 4.48 example.
        assertEquals(4.48, Contrast.ratio(0xFF777777.toInt(), 0xFFFFFFFF.toInt()), 0.01)
    }

    @Test
    fun `translucent colors are blended over what is below`() {
        assertEquals(0xFF808080.toInt(), Contrast.over(0x80FFFFFF.toInt(), 0xFF000000.toInt()))
        assertEquals(0xFF123456.toInt(), Contrast.over(0xFF123456.toInt(), 0xFFFFFFFF.toInt()))
        assertEquals(0xFFFFFFFF.toInt(), Contrast.over(0x00123456, 0xFFFFFFFF.toInt()))
    }

    @Test
    fun `a dark theme without a selected row color gets a dark highlighted row`() {
        // Dark+ (VS Code): no editorSuggestWidget keys, so sora's defaults for a dark theme apply,
        // with its fixed light grey #eeeeee for the highlighted row (the reported bug).
        val editorBg = 0xFF1E1E1E.toInt()
        val result = PopupPalette.resolve(
            editorBackground = editorBg,
            editorForeground = 0xFFD4D4D4.toInt(),
            accent = 0xFFAEAFAD.toInt(),
            theme = PopupColors(
                background = 0xFF212121.toInt(),
                text = 0xFFFFFFFF.toInt(),
                secondaryText = 0xFFFFFFFF.toInt(),
                currentRow = 0xFFEEEEEE.toInt(),
                matchedText = 0xFF64B5F6.toInt(),
            ),
        )
        assertReadable(result, editorBg)
        assertTrue(Contrast.luminance(Contrast.over(result.currentRow, result.background)) < 0.2, "the row stays dark")
    }

    @Test
    fun `readable theme colors are kept`() {
        // Catppuccin Mocha sets every suggest widget color.
        val theme = PopupColors(
            background = 0xFF181825.toInt(),
            text = 0xFFCDD6F4.toInt(),
            secondaryText = 0xFFCDD6F4.toInt(),
            currentRow = 0xFF313244.toInt(),
            matchedText = 0xFFCBA6F7.toInt(),
        )
        val result = PopupPalette.resolve(0xFF1E1E2E.toInt(), 0xFFCDD6F4.toInt(), 0xFFF5E0DC.toInt(), theme)
        assertEquals(theme, result)
    }

    @Test
    fun `a light theme with sora's defaults stays light and readable`() {
        val editorBg = 0xFFFFFFFF.toInt()
        val result = PopupPalette.resolve(
            editorBackground = editorBg,
            editorForeground = 0xFF24292E.toInt(),
            accent = 0xFF044289.toInt(),
            theme = PopupColors(
                background = 0xFFFFFFFF.toInt(),
                text = 0xFF000000.toInt(),
                secondaryText = 0xFF000000.toInt(),
                currentRow = 0xFFEEEEEE.toInt(),
                matchedText = 0xFF2196F3.toInt(),
            ),
        )
        assertReadable(result, editorBg)
        assertTrue(Contrast.luminance(result.background) > 0.8)
    }

    @Test
    fun `a translucent selected row over the list is judged as drawn`() {
        // Ayu Dark: #47526640 over #141821, text from sora's dark default (white).
        val editorBg = 0xFF10141C.toInt()
        val theme = PopupColors(
            background = 0xFF141821.toInt(),
            text = 0xFFFFFFFF.toInt(),
            secondaryText = 0xFFFFFFFF.toInt(),
            currentRow = 0x40475266,
            matchedText = 0xFFE6B450.toInt(),
        )
        val result = PopupPalette.resolve(editorBg, 0xFFBFBDB6.toInt(), 0xFFE6B450.toInt(), theme)
        assertReadable(result, editorBg)
    }

    @Test
    fun `text that matches the list background is replaced`() {
        val editorBg = 0xFF101010.toInt()
        val result = PopupPalette.resolve(
            editorBackground = editorBg,
            editorForeground = 0xFFEEEEEE.toInt(),
            accent = 0xFFFF9900.toInt(),
            theme = PopupColors(
                background = 0xFF202020.toInt(),
                text = 0xFF252525.toInt(),
                secondaryText = 0xFF222222.toInt(),
                currentRow = 0xFF303030.toInt(),
                matchedText = 0xFF202020.toInt(),
            ),
        )
        assertReadable(result, editorBg)
    }

    @Test
    fun `a mid grey list background that no text can be read on is replaced`() {
        val editorBg = 0xFF000000.toInt()
        val result = PopupPalette.resolve(
            editorBackground = editorBg,
            editorForeground = 0xFFFFFFFF.toInt(),
            accent = 0xFF00FF00.toInt(),
            theme = PopupColors(0xFF777777.toInt(), 0xFF808080.toInt(), 0xFF808080.toInt(), 0xFF7A7A7A.toInt(), 0xFF808080.toInt()),
        )
        assertReadable(result, editorBg)
    }

    @Test
    fun `a list without a theme color takes a shade of the editor background`() {
        // Solarized Dark: sora would draw the list in its grey #212121 on a teal editor.
        val editorBg = 0xFF002B36.toInt()
        val result = PopupPalette.resolve(
            editorBackground = editorBg,
            editorForeground = 0xFF839496.toInt(),
            accent = 0xFFD30102.toInt(),
            theme = PopupColors(0xFF212121.toInt(), Contrast.WHITE, Contrast.WHITE, 0xFFEEEEEE.toInt(), 0xFF4DAAFC.toInt()),
            themedBackground = false,
        )
        assertReadable(result, editorBg)
        assertTrue(Contrast.ratio(result.background, editorBg) < 1.3, "close to the editor background")
        assertTrue((result.background and 0xFF) > (result.background ushr 16 and 0xFF), "keeps the teal hue")
    }

    @Test
    fun `a tooltip keeps a readable pair and falls back to the list colors otherwise`() {
        val list = PopupColors(0xFF1E1E1E.toInt(), 0xFFD4D4D4.toInt(), 0xFFAAAAAA.toInt(), 0xFF3A3A3A.toInt(), 0xFF64B5F6.toInt())
        assertEquals(0xFF2A2A2A.toInt() to 0xFFF5F5F5.toInt(), PopupPalette.readablePair(0xFF2A2A2A.toInt(), 0xFFF5F5F5.toInt(), list))
        assertEquals(list.background to list.text, PopupPalette.readablePair(0xFFFEFEFE.toInt(), 0xFFEEEEEE.toInt(), list))
        // Background fine, text unreadable: only the text changes.
        assertEquals(0xFF2A2A2A.toInt() to list.text, PopupPalette.readablePair(0xFF2A2A2A.toInt(), 0xFF303030.toInt(), list))
    }

    @Test
    fun `an icon hue stays where it is readable and moves where it is not`() {
        val blue = 0xFF61AFEF.toInt()
        assertEquals(blue, PopupPalette.readableHue(blue, Contrast.BLACK))
        val onLight = PopupPalette.readableHue(blue, Contrast.WHITE, 0xFFDDDDDD.toInt())
        assertTrue(Contrast.ratio(onLight, Contrast.WHITE) >= PopupPalette.TEXT_CONTRAST)
        assertTrue(Contrast.ratio(onLight, 0xFFDDDDDD.toInt()) >= PopupPalette.TEXT_CONTRAST)
    }
}
