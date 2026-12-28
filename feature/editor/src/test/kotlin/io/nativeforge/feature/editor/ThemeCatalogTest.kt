package io.nativeforge.feature.editor

import com.google.gson.JsonElement
import com.google.gson.JsonObject
import com.google.gson.JsonParser
import io.nativeforge.core.common.color.Contrast
import io.nativeforge.core.common.color.PopupColors
import io.nativeforge.core.common.color.PopupPalette
import io.nativeforge.core.common.color.ScrollBarPalette
import io.nativeforge.core.ui.theme.AppTheme
import java.io.File
import kotlin.math.pow
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertTrue
import androidx.compose.ui.graphics.Color as ComposeColor

/** Checks the bundled editor themes and that every app theme pairs with one of them. */
class ThemeCatalogTest {
    private val themesDir = File("src/main/assets/textmate/themes")

    private fun json(theme: EditorTheme): JsonObject {
        val file = File(themesDir, "${theme.id}.json")
        assertTrue(file.isFile, "Missing ${file.path}")
        return JsonParser.parseString(file.readText()).asJsonObject
    }

    @Test
    fun editorThemeIdsAndNamesAreUnique() {
        assertEquals(EditorTheme.entries.size, EditorTheme.entries.map { it.id }.toSet().size)
        assertEquals(EditorTheme.entries.size, EditorTheme.entries.map { it.displayName }.toSet().size)
    }

    @Test
    fun everyEditorThemeHasEditorColorsMatchingItsKind() {
        EditorTheme.entries.forEach { theme ->
            val colors = json(theme).getAsJsonObject("colors")
            assertNotNull(colors, "${theme.id}: no colors")
            val background = colors.get("editor.background")?.asString
            assertNotNull(background, "${theme.id}: no editor.background")
            assertNotNull(colors.get("editor.foreground")?.asString, "${theme.id}: no editor.foreground")
            assertEquals(theme.isDark, luminance(hex(background)) < 0.5, "${theme.id}: isDark does not match its background")
        }
    }

    /** sora-editor parses only `#RRGGBB` and `#RRGGBBAA`; `#fff` throws while the theme is applied. */
    @Test
    fun everyColorUsesALongHexForm() {
        val bad = mutableListOf<String>()
        EditorTheme.entries.forEach { theme ->
            strings(json(theme)) { value ->
                if (value.startsWith("#") && value.length != 7 && value.length != 9) bad += "${theme.id}: $value"
            }
        }
        assertTrue(bad.isEmpty(), bad.joinToString("\n"))
    }

    /** sora-editor reads the unnumbered keys; VS Code's newer `...background1` alone leaves its default guides. */
    @Test
    fun coreThemesColorTheIndentGuides() {
        val core = EditorTheme.entries.filter { it.id.startsWith("core-theme") }
        assertEquals(44, core.size)
        core.forEach { theme ->
            val colors = json(theme).getAsJsonObject("colors")
            listOf("editorIndentGuide.background", "editorIndentGuide.activeBackground").forEach { key ->
                assertEquals(colors.get("${key}1")?.asString, colors.get(key)?.asString, "${theme.id}: $key")
            }
        }
    }

    @Test
    fun everyAppThemeHasAMatchingEditorTheme() {
        AppTheme.entries.forEach { app ->
            val editor = EditorTheme.entries.firstOrNull { it.id == app.editorThemeId }
            assertNotNull(editor, "${app.name}: unknown editor theme ${app.editorThemeId}")
            assertEquals(app.palette.isDark, editor.isDark, "${app.name}: light/dark differs from ${editor.id}")
        }
        assertEquals(AppTheme.entries.size, AppTheme.entries.map { it.displayName }.toSet().size)
    }

    /** Core Theme was called Nanquim; settings saved then must keep the theme the user picked. */
    @Test
    fun themesSavedAsNanquimOpenAsCore() {
        assertEquals(EditorTheme.CORE, EditorTheme.fromId("nanquim"))
        assertEquals(EditorTheme.CORE_IR_DUNE, EditorTheme.fromId("nanquim-ir-dune"))
        assertEquals(AppTheme.CORE, AppTheme.fromName("NANQUIM"))
        assertEquals(AppTheme.CORE_IR_DUNE, AppTheme.fromName("NANQUIM_IR_DUNE"))
    }

    @Test
    fun unknownThemesFallBackToTheDefault() {
        listOf(null, "", "gone", "nanquim-gone", "nanquimblack").forEach { assertEquals(EditorTheme.DEFAULT, EditorTheme.fromId(it), "$it") }
        listOf(null, "", "GONE", "NANQUIM_GONE", "NANQUIMBLACK").forEach { assertEquals(AppTheme.DEFAULT, AppTheme.fromName(it), "$it") }
    }

    @Test
    fun appThemeTextIsReadable() {
        AppTheme.entries.forEach { theme ->
            val p = theme.palette
            listOf(p.background, p.panel, p.raised).forEach { surface ->
                assertTrue(contrast(p.text, surface) >= 4.5, "${theme.name}: text on $surface")
            }
            listOf(p.background, p.panel).forEach { surface ->
                assertTrue(contrast(p.textMuted, surface) >= 3.0, "${theme.name}: muted text on $surface")
            }
            assertTrue(contrast(p.text, p.accentContainer) >= 4.5, "${theme.name}: text on accent container")
            assertTrue(contrast(p.onAccent, p.accent) >= 3.0, "${theme.name}: text on accent")
            assertTrue(contrast(p.accent, p.background) >= 3.0, "${theme.name}: accent on background")
        }
    }

    /**
     * The completion list as sora would colour it for each theme (the theme's
     * `editorSuggestWidget.*` keys, else sora's defaults for a dark or light theme), after
     * [ReadableColorScheme] repaired it: text readable on the list and on the highlighted row,
     * and the highlighted row visible (issue: white first suggestion on dark themes).
     */
    @Test
    fun everyThemeHasReadableCompletionPopups() {
        EditorTheme.entries.forEach { theme ->
            val colors = json(theme).getAsJsonObject("colors")
            fun color(key: String, default: Int): Int = colors.get(key)?.asString?.let(::argb) ?: default
            val dark = theme.isDark
            val editorBackground = color("editor.background", if (dark) 0xFF212121.toInt() else Contrast.WHITE)
            val list = PopupPalette.resolve(
                editorBackground = editorBackground,
                editorForeground = color("editor.foreground", if (dark) Contrast.WHITE else Contrast.BLACK),
                accent = color("editorCursor.foreground", 0xDD536DFE.toInt()),
                theme = PopupColors(
                    background = color("editorSuggestWidget.background", if (dark) 0xFF212121.toInt() else Contrast.WHITE),
                    text = color("editorSuggestWidget.foreground", if (dark) Contrast.WHITE else Contrast.BLACK),
                    secondaryText = if (dark) Contrast.WHITE else Contrast.BLACK,
                    currentRow = color("editorSuggestWidget.selectedBackground", 0xFFEEEEEE.toInt()),
                    matchedText = color("editorSuggestWidget.highlightForeground", 0xFF4DAAFC.toInt()),
                ),
                themedBackground = colors.has("editorSuggestWidget.background"),
            )
            val bg = Contrast.over(list.background, Contrast.over(editorBackground, Contrast.BLACK))
            val row = Contrast.over(list.currentRow, bg)
            val text = Contrast.over(list.text, bg)
            assertTrue(Contrast.ratio(text, bg) >= PopupPalette.TEXT_CONTRAST, "${theme.id}: suggestion text on the list")
            assertTrue(Contrast.ratio(text, row) >= PopupPalette.TEXT_CONTRAST, "${theme.id}: text on the highlighted suggestion")
            assertTrue(Contrast.ratio(row, bg) >= PopupPalette.ROW_CONTRAST, "${theme.id}: highlighted suggestion visible")
            assertEquals(dark, Contrast.luminance(row) < 0.5, "${theme.id}: highlighted row matches the theme's kind")
        }
    }

    @Test
    fun everyThemeHasAQuietButVisibleScrollBar() {
        EditorTheme.entries.forEach { theme ->
            val colors = json(theme).getAsJsonObject("colors")
            val background = argb(colors.get("editor.background").asString)
            val bar = ScrollBarPalette.resolve(background, argb(colors.get("editor.foreground").asString))
            assertTrue(Contrast.ratio(bar.thumb, background) in ScrollBarPalette.THUMB_CONTRAST..2.2, "${theme.id}: scroll bar")
            assertTrue(Contrast.ratio(bar.pressed, background) >= ScrollBarPalette.PRESSED_CONTRAST, "${theme.id}: dragged scroll bar")
            assertEquals(theme.isDark, Contrast.luminance(bar.thumb) < 0.3, "${theme.id}: scroll bar matches the theme's kind")
        }
    }

    /** `#RRGGBB` or `#RRGGBBAA` as ARGB, as sora reads theme colours. */
    private fun argb(value: String): Int {
        val hex = value.removePrefix("#")
        val rgb = hex.take(6).toLong(16)
        val alpha = if (hex.length == 8) hex.substring(6).toLong(16) else 0xFF
        return ((alpha shl 24) or rgb).toInt()
    }

    private fun strings(element: JsonElement, onString: (String) -> Unit) {
        when {
            element.isJsonObject -> element.asJsonObject.entrySet().forEach { strings(it.value, onString) }
            element.isJsonArray -> element.asJsonArray.forEach { strings(it, onString) }
            element.isJsonPrimitive && element.asJsonPrimitive.isString -> onString(element.asString)
        }
    }

    private fun hex(value: String): ComposeColor {
        val rgb = value.removePrefix("#").take(6).toLong(16)
        return ComposeColor(0xFF000000 or rgb)
    }

    /** WCAG relative luminance. */
    private fun luminance(color: ComposeColor): Double {
        fun channel(c: Float): Double = if (c <= 0.03928f) c / 12.92 else ((c + 0.055) / 1.055).pow(2.4)
        return 0.2126 * channel(color.red) + 0.7152 * channel(color.green) + 0.0722 * channel(color.blue)
    }

    private fun contrast(a: ComposeColor, b: ComposeColor): Double {
        val (hi, lo) = listOf(luminance(a), luminance(b)).sortedDescending()
        return (hi + 0.05) / (lo + 0.05)
    }
}
