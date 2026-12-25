package io.nativeforge.app.ui.workspace.commands

import android.view.KeyEvent
import androidx.annotation.StringRes
import io.nativeforge.app.R

/** A key combination, VS Code style. */
data class KeyChord(val keyCode: Int, val ctrl: Boolean = false, val shift: Boolean = false, val alt: Boolean = false) {
    fun matches(event: KeyEvent): Boolean =
        event.keyCode == keyCode && event.isCtrlPressed == ctrl && event.isShiftPressed == shift && event.isAltPressed == alt

    /** Text such as "Ctrl+Shift+B". */
    val label: String
        get() = buildList {
            if (ctrl) add("Ctrl")
            if (shift) add("Shift")
            if (alt) add("Alt")
            add(keyName(keyCode))
        }.joinToString("+")

    private fun keyName(code: Int): String = when (code) {
        KeyEvent.KEYCODE_SPACE -> "Space"
        KeyEvent.KEYCODE_SLASH -> "/"
        KeyEvent.KEYCODE_BACKSLASH -> "\\"
        KeyEvent.KEYCODE_GRAVE -> "`"
        KeyEvent.KEYCODE_EQUALS -> "="
        KeyEvent.KEYCODE_PLUS -> "+"
        KeyEvent.KEYCODE_MINUS -> "-"
        KeyEvent.KEYCODE_TAB -> "Tab"
        KeyEvent.KEYCODE_PAGE_UP -> "PageUp"
        KeyEvent.KEYCODE_PAGE_DOWN -> "PageDown"
        KeyEvent.KEYCODE_DPAD_UP -> "Up"
        KeyEvent.KEYCODE_DPAD_DOWN -> "Down"
        KeyEvent.KEYCODE_ESCAPE -> "Esc"
        in KeyEvent.KEYCODE_F1..KeyEvent.KEYCODE_F12 -> "F${code - KeyEvent.KEYCODE_F1 + 1}"
        else -> KeyEvent.keyCodeToString(code).removePrefix("KEYCODE_")
    }
}

/**
 * Every action of the workspace that a physical keyboard or the command palette can run.
 * Shortcuts follow VS Code so they feel familiar on a tablet or Chromebook keyboard.
 */
enum class WorkspaceCommand(@StringRes val titleRes: Int, val chords: List<KeyChord>) {
    COMMAND_PALETTE(R.string.command_command_palette, listOf(KeyChord(KeyEvent.KEYCODE_P, ctrl = true, shift = true), KeyChord(KeyEvent.KEYCODE_F1))),
    QUICK_OPEN(R.string.command_quick_open, listOf(KeyChord(KeyEvent.KEYCODE_P, ctrl = true))),
    SAVE(R.string.command_save, listOf(KeyChord(KeyEvent.KEYCODE_S, ctrl = true))),
    BUILD(R.string.command_build, listOf(KeyChord(KeyEvent.KEYCODE_B, ctrl = true, shift = true), KeyChord(KeyEvent.KEYCODE_F7))),
    RUN(R.string.command_run, listOf(KeyChord(KeyEvent.KEYCODE_F5), KeyChord(KeyEvent.KEYCODE_F5, ctrl = true))),
    CANCEL_BUILD(R.string.command_cancel_build, listOf(KeyChord(KeyEvent.KEYCODE_F5, shift = true))),
    CLEAN_BUILD(R.string.command_clean_build, emptyList()),
    RUN_TESTS(R.string.command_run_tests, emptyList()),
    CHOOSE_PROGRAM(R.string.command_choose_program, emptyList()),
    FIND(R.string.command_find, listOf(KeyChord(KeyEvent.KEYCODE_F, ctrl = true))),
    REPLACE(R.string.command_replace, listOf(KeyChord(KeyEvent.KEYCODE_H, ctrl = true))),
    SEARCH_IN_PROJECT(R.string.command_search_in_project, listOf(KeyChord(KeyEvent.KEYCODE_F, ctrl = true, shift = true))),
    FIND_NEXT(R.string.command_find_next, listOf(KeyChord(KeyEvent.KEYCODE_F3))),
    FIND_PREVIOUS(R.string.command_find_previous, listOf(KeyChord(KeyEvent.KEYCODE_F3, shift = true))),
    GO_TO_LINE(R.string.command_go_to_line, listOf(KeyChord(KeyEvent.KEYCODE_G, ctrl = true))),
    COMPLETE(R.string.command_complete, listOf(KeyChord(KeyEvent.KEYCODE_SPACE, ctrl = true))),
    GO_TO_DEFINITION(R.string.command_go_to_definition, listOf(KeyChord(KeyEvent.KEYCODE_F12))),
    FIND_REFERENCES(R.string.command_find_references, listOf(KeyChord(KeyEvent.KEYCODE_F12, shift = true))),
    PARAMETER_HINTS(R.string.command_parameter_hints, listOf(KeyChord(KeyEvent.KEYCODE_SPACE, ctrl = true, shift = true))),
    RENAME(R.string.command_rename, listOf(KeyChord(KeyEvent.KEYCODE_F2))),
    SHOW_HOVER(R.string.command_show_hover, listOf(KeyChord(KeyEvent.KEYCODE_I, ctrl = true, shift = true))),
    FORMAT(R.string.command_format, listOf(KeyChord(KeyEvent.KEYCODE_F, shift = true, alt = true))),
    TAB_WIDTH(R.string.command_tab_width, emptyList()),
    CONVERT_INDENTATION(R.string.command_convert_indentation, emptyList()),
    CONVERT_PROJECT_INDENTATION(R.string.command_convert_project_indentation, emptyList()),
    REANALYZE(R.string.command_reanalyze, emptyList()),
    TOGGLE_COMMENT(R.string.command_toggle_comment, listOf(KeyChord(KeyEvent.KEYCODE_SLASH, ctrl = true))),
    DUPLICATE_LINE(R.string.command_duplicate_line, listOf(KeyChord(KeyEvent.KEYCODE_DPAD_DOWN, shift = true, alt = true), KeyChord(KeyEvent.KEYCODE_D, ctrl = true, shift = true))),
    MOVE_LINE_UP(R.string.command_move_line_up, listOf(KeyChord(KeyEvent.KEYCODE_DPAD_UP, alt = true))),
    MOVE_LINE_DOWN(R.string.command_move_line_down, listOf(KeyChord(KeyEvent.KEYCODE_DPAD_DOWN, alt = true))),
    DELETE_LINE(R.string.command_delete_line, listOf(KeyChord(KeyEvent.KEYCODE_K, ctrl = true, shift = true))),
    NEXT_TAB(R.string.command_next_tab, listOf(KeyChord(KeyEvent.KEYCODE_TAB, ctrl = true), KeyChord(KeyEvent.KEYCODE_PAGE_DOWN, ctrl = true))),
    PREVIOUS_TAB(R.string.command_previous_tab, listOf(KeyChord(KeyEvent.KEYCODE_TAB, ctrl = true, shift = true), KeyChord(KeyEvent.KEYCODE_PAGE_UP, ctrl = true))),
    CLOSE_TAB(R.string.command_close_tab, listOf(KeyChord(KeyEvent.KEYCODE_W, ctrl = true))),
    NEW_FILE(R.string.command_new_file, listOf(KeyChord(KeyEvent.KEYCODE_N, ctrl = true))),
    SPLIT_EDITOR(R.string.command_split_editor, listOf(KeyChord(KeyEvent.KEYCODE_BACKSLASH, ctrl = true))),
    FOCUS_OTHER_EDITOR(R.string.command_focus_other_editor, listOf(KeyChord(KeyEvent.KEYCODE_2, ctrl = true))),
    TOGGLE_EXPLORER(R.string.command_toggle_explorer, listOf(KeyChord(KeyEvent.KEYCODE_B, ctrl = true))),
    TOGGLE_PANEL(R.string.command_toggle_panel, listOf(KeyChord(KeyEvent.KEYCODE_J, ctrl = true))),
    TERMINAL(R.string.command_terminal, listOf(KeyChord(KeyEvent.KEYCODE_GRAVE, ctrl = true))),
    ZOOM_IN(R.string.command_zoom_in, listOf(KeyChord(KeyEvent.KEYCODE_EQUALS, ctrl = true), KeyChord(KeyEvent.KEYCODE_PLUS, ctrl = true), KeyChord(KeyEvent.KEYCODE_NUMPAD_ADD, ctrl = true))),
    ZOOM_OUT(R.string.command_zoom_out, listOf(KeyChord(KeyEvent.KEYCODE_MINUS, ctrl = true), KeyChord(KeyEvent.KEYCODE_NUMPAD_SUBTRACT, ctrl = true))),
    LIBRARIES(R.string.command_libraries, emptyList()),
    BUILD_SETTINGS(R.string.command_build_settings, emptyList()),
    TOGGLE_READ_ONLY(R.string.command_toggle_read_only, emptyList()),
    PROGRAM_LOG(R.string.command_program_log, emptyList()),
    EXPORT(R.string.command_export, emptyList()),
    PACKAGES(R.string.command_packages, emptyList()),
    SETTINGS(R.string.command_settings, listOf(KeyChord(KeyEvent.KEYCODE_COMMA, ctrl = true))),
    ;

    val shortcutLabel: String get() = chords.firstOrNull()?.label.orEmpty()

    companion object {
        /** The command bound to [event], or null. Only key-down events are matched. */
        fun forKey(event: KeyEvent): WorkspaceCommand? {
            if (event.action != KeyEvent.ACTION_DOWN) return null
            return entries.firstOrNull { command -> command.chords.any { it.matches(event) } }
        }
    }
}

/**
 * Hands hardware key events from the activity to the screen that is showing. The
 * workspace registers a handler while it is visible; MainActivity calls [dispatch]
 * before the focused view (the code editor) sees the key.
 */
object KeyboardShortcuts {
    @Volatile var handler: ((KeyEvent) -> Boolean)? = null

    fun dispatch(event: KeyEvent): Boolean = handler?.invoke(event) ?: false
}
