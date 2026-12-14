package io.nativeforge.feature.editor

import androidx.compose.ui.res.stringResource
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.Redo
import androidx.compose.material.icons.automirrored.filled.Undo
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Functions
import androidx.compose.material.icons.automirrored.filled.ManageSearch
import androidx.compose.material.icons.filled.MyLocation
import androidx.compose.material.icons.filled.DriveFileRenameOutline
import androidx.compose.material.icons.automirrored.filled.FormatIndentIncrease
import androidx.compose.material.icons.filled.ContentCopy
import androidx.compose.material.icons.filled.ContentCut
import androidx.compose.material.icons.filled.ContentPaste
import androidx.compose.material.icons.filled.KeyboardArrowDown
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowLeft
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material.icons.filled.KeyboardArrowUp
import androidx.compose.material.icons.filled.KeyboardHide
import androidx.compose.material.icons.filled.LibraryAdd
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.filled.SelectAll
import androidx.compose.material.icons.filled.FirstPage
import androidx.compose.material.icons.automirrored.filled.LastPage
import androidx.compose.material.icons.automirrored.filled.KeyboardTab
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.VerticalDivider
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.runtime.collectAsState
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.CodeTextStyle
import io.github.rosemoe.sora.widget.CodeEditor as SoraCodeEditor

/** Compose wrapper around Sora's code editor with TextMate highlighting. */
@Composable
fun CodeEditor(
    controller: CodeEditorController,
    modifier: Modifier = Modifier,
    preferences: EditorPreferences = EditorPreferences(),
    /** A pinch zoom ended on this size (whole sp); save it so Settings matches the editor. */
    onFontSizeChange: ((Float) -> Unit)? = null,
) {
    val currentOnFontSizeChange by rememberUpdatedState(onFontSizeChange)
    AndroidView(
        modifier = modifier,
        factory = { context ->
            TextMateBootstrap.ensureInitialized(context)
            SoraCodeEditor(context).also { controller.attach(it, preferences) }
        },
        update = { controller.applyPreferences(preferences) },
        onRelease = { it.release() },
    )
    DisposableEffect(controller) {
        controller.onFontSizeChanged = { size -> currentOnFontSizeChange?.invoke(size) }
        onDispose {
            controller.onFontSizeChanged = null
            controller.detach()
        }
    }
}

/** Symbols that are awkward to type on a phone keyboard. `|` marks where the caret lands. */
private val SYMBOLS = listOf(
    "{" to "{|}", "}" to "}|", "(" to "(|)", ")" to ")|", ";" to ";|", "[" to "[|]", "]" to "]|",
    "<" to "<|>", ">" to ">|", "\"" to "\"|\"", "'" to "'|'", "#" to "#|", "&" to "&|", "*" to "*|",
    "=" to "=|", "+" to "+|", "-" to "-|", "/" to "/|", "\\" to "\\\\|", "|" to "\\||", ":" to ":|",
    "!" to "!|", "%" to "%|", "^" to "^|", "~" to "~|", "," to ",|", "." to ".|", "_" to "_|", "->" to "->|",
    "::" to "::|",
)

/** Common C/C++ snippets. */
private val SNIPPETS = listOf(
    "#include" to "#include <|>",
    "printf" to "printf(\"|\\n\");",
    "cout" to "std::cout << | << std::endl;",
    "if" to "if (|) {\n}",
    "for" to "for (int i = 0; i < |; i++) {\n}",
    "while" to "while (|) {\n}",
    "main" to "int main(void) {\n    |\n    return 0;\n}",
    "struct" to "struct | {\n};",
)

private fun insertTemplate(controller: CodeEditorController, template: String) {
    // "\|" is a literal pipe; a single "|" is the caret marker.
    val literal = template.replace("\\|", "\u0000")
    val caret = literal.indexOf('|').coerceAtLeast(0)
    val text = literal.replace("|", "").replace('\u0000', '|')
    controller.insert(text, caret)
}

/**
 * Two-row keyboard accessory: editing actions (with prominent undo/redo) on
 * top, symbols and snippets below. Both rows scroll horizontally.
 */
@Composable
fun EditorAccessoryBar(
    controller: CodeEditorController,
    onFind: () -> Unit,
    modifier: Modifier = Modifier,
    showActions: Boolean = true,
    showSymbols: Boolean = true,
    codeActions: CodeActions? = null,
    /** The button that opens the suggestions list (Ctrl+Space), right after undo/redo. */
    showCompletionButton: Boolean = true,
) {
    val state by controller.state.collectAsState()
    var showSnippets by rememberSaveable { mutableStateOf(false) }
    val accent = MaterialTheme.colorScheme.primary
    Surface(modifier = modifier.fillMaxWidth(), color = MaterialTheme.colorScheme.surfaceContainerLow) {
        Column {
            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
            if (showActions) Row(
                Modifier.fillMaxWidth().height(40.dp).horizontalScroll(rememberScrollState()).padding(horizontal = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                ToolbarIconButton(Icons.AutoMirrored.Filled.Undo, stringResource(R.string.editor_undo), controller::undo, enabled = state.canUndo, tint = accent, highlighted = state.canUndo)
                ToolbarIconButton(Icons.AutoMirrored.Filled.Redo, stringResource(R.string.editor_redo), controller::redo, enabled = state.canRedo, tint = accent, highlighted = state.canRedo)
                // Next to undo, so it is on screen without scrolling the row on a phone. A plain
                // "{…}" (fill in code) like the other text buttons, not an assistant-style icon.
                if (showCompletionButton) TextAction("{…}", stringResource(R.string.editor_suggestions), controller::requestCompletion)
                BarDivider()
                ToolbarIconButton(Icons.AutoMirrored.Filled.KeyboardTab, stringResource(R.string.editor_tab), controller::insertTab)
                ToolbarIconButton(Icons.AutoMirrored.Filled.KeyboardArrowLeft, stringResource(R.string.editor_left), { controller.move(CaretMove.LEFT) })
                ToolbarIconButton(Icons.Filled.KeyboardArrowDown, stringResource(R.string.editor_down), { controller.move(CaretMove.DOWN) })
                ToolbarIconButton(Icons.Filled.KeyboardArrowUp, stringResource(R.string.editor_up), { controller.move(CaretMove.UP) })
                ToolbarIconButton(Icons.AutoMirrored.Filled.KeyboardArrowRight, stringResource(R.string.editor_right), { controller.move(CaretMove.RIGHT) })
                ToolbarIconButton(Icons.Filled.FirstPage, stringResource(R.string.editor_line_start), { controller.move(CaretMove.LINE_START) })
                ToolbarIconButton(Icons.AutoMirrored.Filled.LastPage, stringResource(R.string.editor_line_end), { controller.move(CaretMove.LINE_END) })
                BarDivider()
                TextAction("//", stringResource(R.string.editor_toggle_comment), controller::toggleComment)
                TextAction("⧉", stringResource(R.string.editor_duplicate_line), controller::duplicateLine)
                ToolbarIconButton(Icons.Filled.SelectAll, stringResource(R.string.editor_select_all), controller::selectAll)
                ToolbarIconButton(Icons.Filled.ContentCopy, stringResource(R.string.editor_copy), controller::copy)
                ToolbarIconButton(Icons.Filled.ContentCut, stringResource(R.string.editor_cut), controller::cut)
                ToolbarIconButton(Icons.Filled.ContentPaste, stringResource(R.string.editor_paste), controller::paste)
                BarDivider()
                ToolbarIconButton(Icons.Filled.Search, stringResource(R.string.editor_find_replace), onFind)
                if (codeActions != null) {
                    BarDivider()
                    ToolbarIconButton(Icons.Filled.MyLocation, stringResource(R.string.editor_go_to_definition), codeActions.onDefinition)
                    codeActions.onReferences?.let { ToolbarIconButton(Icons.AutoMirrored.Filled.ManageSearch, stringResource(R.string.editor_find_references), it) }
                    codeActions.onParameterHints?.let { ToolbarIconButton(Icons.Filled.Functions, stringResource(R.string.editor_parameter_hints), it) }
                    ToolbarIconButton(Icons.Filled.DriveFileRenameOutline, stringResource(R.string.editor_rename_symbol), codeActions.onRename)
                    ToolbarIconButton(Icons.AutoMirrored.Filled.FormatIndentIncrease, stringResource(R.string.editor_format_document), codeActions.onFormat)
                }
                ToolbarIconButton(Icons.Filled.LibraryAdd, stringResource(R.string.editor_snippets), { showSnippets = !showSnippets }, highlighted = showSnippets)
                ToolbarIconButton(Icons.Filled.KeyboardHide, stringResource(R.string.editor_hide_keyboard), controller::hideKeyboard)
            }
            if (showSymbols) {
                Row(
                    Modifier.fillMaxWidth().height(36.dp).horizontalScroll(rememberScrollState()).padding(horizontal = 2.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    val items = if (showSnippets) SNIPPETS else SYMBOLS
                    items.forEach { (label, template) ->
                        KeyCap(label) { insertTemplate(controller, template) }
                    }
                }
            }
        }
    }
}

@Composable
private fun BarDivider() {
    VerticalDivider(Modifier.height(20.dp).padding(horizontal = 2.dp), color = MaterialTheme.colorScheme.outlineVariant)
}

@Composable
private fun TextAction(label: String, description: String, onClick: () -> Unit) {
    Box(
        Modifier.heightIn(min = 36.dp).widthIn(min = 36.dp).clickable(onClickLabel = description, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(label, fontFamily = FontFamily.Monospace, fontSize = 14.sp)
    }
}

@Composable
private fun KeyCap(label: String, onClick: () -> Unit) {
    Box(
        Modifier.fillMaxHeight().widthIn(min = 34.dp).clickable(onClick = onClick).padding(horizontal = 8.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(label, fontFamily = FontFamily.Monospace, fontSize = 15.sp, color = MaterialTheme.colorScheme.onSurface)
    }
}

/**
 * Code intelligence buttons for the accessory bar (touch equivalents of F12, Shift+F12,
 * Ctrl+Shift+Space, F2 and Shift+Alt+F). Null actions are left out (turned off in Settings).
 */
class CodeActions(
    val onDefinition: () -> Unit,
    val onRename: () -> Unit,
    val onFormat: () -> Unit,
    val onReferences: (() -> Unit)? = null,
    val onParameterHints: (() -> Unit)? = null,
)

/** Compact find/replace bar shown above the editor. */
@Composable
fun FindReplaceBar(
    controller: CodeEditorController,
    onClose: () -> Unit,
    modifier: Modifier = Modifier,
    startWithReplace: Boolean = false,
) {
    val state by controller.state.collectAsState()
    var query by rememberSaveable { mutableStateOf("") }
    var replacement by rememberSaveable { mutableStateOf("") }
    var showReplace by rememberSaveable(startWithReplace) { mutableStateOf(startWithReplace) }
    val focus = remember { FocusRequester() }
    LaunchedEffect(Unit) { focus.requestFocus() }

    Surface(modifier = modifier.fillMaxWidth(), color = MaterialTheme.colorScheme.surfaceContainerHigh) {
        Column(Modifier.padding(horizontal = 4.dp, vertical = 2.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                TextAction(if (showReplace) "▾" else "▸", stringResource(R.string.editor_toggle_replace), { showReplace = !showReplace })
                InlineField(
                    value = query,
                    onValueChange = { query = it; controller.search(it) },
                    placeholder = stringResource(R.string.editor_find),
                    modifier = Modifier.weight(1f).focusRequester(focus),
                    onDone = controller::findNext,
                )
                val counter = when {
                    query.isEmpty() -> ""
                    state.searchMatches == 0 -> "0"
                    else -> "${state.searchIndex + 1}/${state.searchMatches}"
                }
                Text(counter, style = MaterialTheme.typography.labelSmall, modifier = Modifier.padding(horizontal = 4.dp))
                ToolbarIconButton(Icons.Filled.KeyboardArrowUp, stringResource(R.string.editor_previous_match), controller::findPrevious, enabled = state.searchMatches > 0)
                ToolbarIconButton(Icons.Filled.KeyboardArrowDown, stringResource(R.string.editor_next_match), controller::findNext, enabled = state.searchMatches > 0)
                ToolbarIconButton(Icons.Filled.Close, stringResource(R.string.editor_close), { controller.stopSearch(); onClose() })
            }
            if (showReplace) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.width(36.dp))
                    InlineField(replacement, { replacement = it }, stringResource(R.string.editor_replace), Modifier.weight(1f), onDone = { controller.replaceCurrent(replacement) })
                    TextAction("1", stringResource(R.string.editor_replace), { controller.replaceCurrent(replacement) })
                    TextAction(stringResource(R.string.editor_replace_all_short), stringResource(R.string.editor_replace_all), { controller.replaceAll(replacement) })
                }
            }
        }
    }
}

@Composable
private fun InlineField(
    value: String,
    onValueChange: (String) -> Unit,
    placeholder: String,
    modifier: Modifier = Modifier,
    onDone: () -> Unit = {},
) {
    val colors = MaterialTheme.colorScheme
    BasicTextField(
        value = value,
        onValueChange = onValueChange,
        singleLine = true,
        textStyle = CodeTextStyle.copy(color = colors.onSurface, fontSize = 13.sp),
        cursorBrush = SolidColor(colors.primary),
        keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
        keyboardActions = KeyboardActions(onSearch = { onDone() }),
        modifier = modifier.height(30.dp),
        decorationBox = { inner ->
            Surface(color = colors.surfaceContainerLowest, shape = MaterialTheme.shapes.extraSmall) {
                Box(Modifier.fillMaxWidth().padding(horizontal = 8.dp), contentAlignment = Alignment.CenterStart) {
                    if (value.isEmpty()) {
                        Text(placeholder, style = CodeTextStyle, color = LocalContentColor.current.copy(alpha = 0.5f))
                    }
                    inner()
                }
            }
        },
    )
}
