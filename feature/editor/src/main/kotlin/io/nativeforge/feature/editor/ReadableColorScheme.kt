package io.nativeforge.feature.editor

import io.github.rosemoe.sora.langs.textmate.TextMateColorScheme
import io.github.rosemoe.sora.langs.textmate.registry.ThemeRegistry
import io.nativeforge.core.common.color.PopupColors
import io.nativeforge.core.common.color.PopupPalette
import io.nativeforge.core.common.color.ScrollBarPalette

/**
 * The TextMate theme's colours, with readable floating windows (completion list, diagnostic
 * tooltip, text actions) whatever the theme sets.
 *
 * Sora draws the highlighted suggestion on a fixed light grey (`#eeeeee`) when the theme has no
 * `editorSuggestWidget.selectedBackground`, so on many dark themes the first suggestion was
 * white text on white. Every time the theme's colours are applied (also when the theme changes
 * under a live scheme) the popup colours are checked with [PopupPalette] and replaced by ones
 * derived from the editor's background and foreground when they fail.
 *
 * Sora also ignores the theme's scroll bar colours and draws a light grey bar everywhere, so
 * they always come from [ScrollBarPalette].
 */
internal class ReadableColorScheme(registry: ThemeRegistry) :
    TextMateColorScheme(registry, registry.currentThemeModel) {

    override fun applyDefault() {
        super.applyDefault()
        repairPopups()
        colorScrollBars()
    }

    private fun colorScrollBars() {
        val bar = ScrollBarPalette.resolve(getColor(WHOLE_BACKGROUND), getColor(TEXT_NORMAL))
        setColor(SCROLL_BAR_THUMB, bar.thumb)
        setColor(SCROLL_BAR_THUMB_PRESSED, bar.pressed)
    }

    /** Also runs from sora's constructor, before this class's fields exist: it only uses colours. */
    private fun repairPopups() {
        val listBackground = getColor(COMPLETION_WND_BACKGROUND)
        val list = PopupPalette.resolve(
            editorBackground = getColor(WHOLE_BACKGROUND),
            editorForeground = getColor(TEXT_NORMAL),
            accent = getColor(SELECTION_INSERT),
            theme = PopupColors(
                background = listBackground,
                text = getColor(COMPLETION_WND_TEXT_PRIMARY),
                secondaryText = getColor(COMPLETION_WND_TEXT_SECONDARY),
                currentRow = getColor(COMPLETION_WND_ITEM_CURRENT),
                matchedText = getColor(COMPLETION_WND_TEXT_MATCHED),
            ),
            // Sora's own default (no editorSuggestWidget.background): use the theme's shade.
            themedBackground = listBackground != soraListDefault(),
        )
        setColor(COMPLETION_WND_BACKGROUND, list.background)
        setColor(COMPLETION_WND_TEXT_PRIMARY, list.text)
        setColor(COMPLETION_WND_TEXT_SECONDARY, list.secondaryText)
        setColor(COMPLETION_WND_ITEM_CURRENT, list.currentRow)
        setColor(COMPLETION_WND_TEXT_MATCHED, list.matchedText)
        // A border that blends in: the theme's corner colour is often sora's white default.
        setColor(COMPLETION_WND_CORNER, list.currentRow)

        repairPair(DIAGNOSTIC_TOOLTIP_BACKGROUND, DIAGNOSTIC_TOOLTIP_BRIEF_MSG, list)
        repairPair(DIAGNOSTIC_TOOLTIP_BACKGROUND, DIAGNOSTIC_TOOLTIP_DETAILED_MSG, list)
        repairPair(HOVER_BACKGROUND, HOVER_TEXT_NORMAL, list)
        repairPair(SIGNATURE_BACKGROUND, SIGNATURE_TEXT_NORMAL, list)
        repairPair(TEXT_ACTION_WINDOW_BACKGROUND, TEXT_ACTION_WINDOW_ICON_COLOR, list)
    }

    private fun soraListDefault(): Int = if (isDark) SORA_DARK_LIST else SORA_LIGHT_LIST

    private fun repairPair(backgroundId: Int, textId: Int, list: PopupColors) {
        val (background, text) = PopupPalette.readablePair(getColor(backgroundId), getColor(textId), list)
        setColor(backgroundId, background)
        setColor(textId, text)
    }

    private companion object {
        /** Sora's defaults for `COMPLETION_WND_BACKGROUND` (EditorColorScheme.applyDefault). */
        const val SORA_DARK_LIST = 0xFF212121.toInt()
        const val SORA_LIGHT_LIST = 0xFFFFFFFF.toInt()
    }
}
