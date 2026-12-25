package io.nativeforge.app.ui.settings

import io.nativeforge.app.R
import androidx.compose.ui.res.stringResource
import android.os.Build
import androidx.compose.foundation.BorderStroke
import io.nativeforge.core.ui.component.readableWidth
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Remove
import androidx.compose.material3.Surface
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.FormSection
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.SegmentedChoice
import io.nativeforge.core.ui.component.SwitchRow
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Check
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import io.nativeforge.app.di.AppContainer
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.nativeforge.app.BuildConfig
import io.nativeforge.app.crash.CrashReportList
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.app.ui.legal.SOURCE_CODE_URL
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.AppTheme
import io.nativeforge.feature.editor.EditorFontSize
import io.nativeforge.feature.editor.EditorTheme
import io.nativeforge.feature.editor.EditorThemeColors
import io.nativeforge.feature.editor.EditorThemePreviews
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlin.math.roundToInt

@Composable
fun SettingsScreen(onBack: () -> Unit, onOpenLicenses: () -> Unit, onOpenPrivacy: () -> Unit) {
    val container = appContainer()
    val repository = container.settings
    val settings by repository.settings.collectAsStateWithLifecycle()
    val update: ((AppSettings) -> AppSettings) -> Unit = repository::update

    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)) {
        CompactTopBar(
            title = stringResource(R.string.settings_title),
            subtitle = stringResource(R.string.settings_subtitle),
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
        )
        Column(
            Modifier
                .fillMaxSize()
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(horizontal = 12.dp, vertical = 12.dp)
                .readableWidth(),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            FormSection(stringResource(R.string.settings_section_appearance)) {
                FieldLabel(stringResource(R.string.settings_app_theme))
                AppThemeList(selected = settings.appTheme, onSelect = repository::setAppTheme)
                Hint(stringResource(R.string.settings_app_theme_hint))
                FieldLabel(stringResource(R.string.settings_editor_theme))
                EditorThemeList(selected = settings.editor.theme) { theme ->
                    update { it.copy(editor = it.editor.copy(theme = theme)) }
                }
            }

            FormSection(stringResource(R.string.settings_section_editor)) {
                StepperRow(stringResource(R.string.settings_editor_font_size), settings.editor.fontSizeSp.roundToInt(), AppSettings.FONT_SIZES) { delta ->
                    update { it.withEditorFontSize(EditorFontSize.step(it.editor.fontSizeSp, delta).toFloat()) }
                }
                Hint(stringResource(R.string.settings_editor_font_size_hint))
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(stringResource(R.string.settings_tab_width), style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
                    SegmentedChoice(
                        options = AppSettings.TAB_WIDTHS,
                        selected = settings.editor.tabWidth,
                        onSelect = { width -> update { it.copy(editor = it.editor.copy(tabWidth = width)) } },
                        label = { stringResource(R.string.settings_tab_width_spaces, it) },
                        modifier = Modifier.width(240.dp),
                    )
                }
                SwitchRow(stringResource(R.string.settings_word_wrap), settings.editor.wordWrap, { on -> update { it.copy(editor = it.editor.copy(wordWrap = on)) } },
                    subtitle = stringResource(R.string.settings_word_wrap_summary))
                SwitchRow(stringResource(R.string.settings_line_numbers), settings.editor.lineNumbers, { on -> update { it.copy(editor = it.editor.copy(lineNumbers = on)) } })
                SwitchRow(stringResource(R.string.settings_highlight_line), settings.editor.highlightCurrentLine,
                    { on -> update { it.copy(editor = it.editor.copy(highlightCurrentLine = on)) } })
                SwitchRow(stringResource(R.string.settings_editing_toolbar), settings.showEditorToolbar, { on -> update { it.copy(showEditorToolbar = on) } },
                    subtitle = stringResource(R.string.settings_editing_toolbar_summary))
                SwitchRow(stringResource(R.string.settings_symbol_row), settings.showSymbolRow, { on -> update { it.copy(showSymbolRow = on) } },
                    subtitle = stringResource(R.string.settings_symbol_row_summary))
            }

            FormSection(stringResource(R.string.settings_section_code_intel)) {
                SwitchRow(stringResource(R.string.settings_completion), settings.codeIntelligence, { on -> update { it.copy(codeIntelligence = on) } },
                    subtitle = stringResource(R.string.settings_completion_summary))
                SwitchRow(stringResource(R.string.settings_enter_accepts), settings.editor.enterAcceptsCompletion,
                    { on -> update { it.copy(editor = it.editor.copy(enterAcceptsCompletion = on)) } },
                    subtitle = stringResource(R.string.settings_enter_accepts_summary))
                SwitchRow(stringResource(R.string.settings_member_completion), settings.editor.memberCompletion,
                    { on -> update { it.copy(editor = it.editor.copy(memberCompletion = on)) } },
                    subtitle = stringResource(R.string.settings_member_completion_summary))
                SwitchRow(stringResource(R.string.settings_completion_button), settings.completionButton, { on -> update { it.copy(completionButton = on) } },
                    subtitle = stringResource(R.string.settings_completion_button_summary))
                SwitchRow(stringResource(R.string.settings_parameter_hints), settings.parameterHints, { on -> update { it.copy(parameterHints = on) } },
                    subtitle = stringResource(R.string.settings_parameter_hints_summary))
                SwitchRow(stringResource(R.string.settings_find_references), settings.findReferences, { on -> update { it.copy(findReferences = on) } },
                    subtitle = stringResource(R.string.settings_find_references_summary))
                SwitchRow(stringResource(R.string.settings_clang_tidy), settings.clangTidy, { on -> update { it.copy(clangTidy = on) } },
                    subtitle = stringResource(R.string.settings_clang_tidy_summary))
                FieldLabel(stringResource(R.string.settings_format_style))
                Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    io.nativeforge.core.codeintel.FormatStyle.entries.forEach { style ->
                        androidx.compose.material3.FilterChip(
                            selected = style == settings.formatStyle,
                            onClick = { update { it.copy(formatStyle = style) } },
                            label = { Text(style.clangName, style = MaterialTheme.typography.labelMedium) },
                        )
                    }
                }
                SwitchRow(stringResource(R.string.settings_format_on_save), settings.formatOnSave, { on -> update { it.copy(formatOnSave = on) } },
                    subtitle = stringResource(R.string.settings_format_on_save_summary))
            }

            FormSection(stringResource(R.string.settings_section_workspace)) {
                SwitchRow(stringResource(R.string.settings_auto_save), settings.autoSave, { on -> update { it.copy(autoSave = on) } },
                    subtitle = stringResource(R.string.settings_auto_save_summary))
                SwitchRow(stringResource(R.string.settings_explorer_swipe), settings.explorerSwipe, { on -> update { it.copy(explorerSwipe = on) } },
                    subtitle = stringResource(R.string.settings_explorer_swipe_summary))
                SwitchRow(stringResource(R.string.settings_collapse_output), settings.collapseOutputOnKeyboard, { on -> update { it.copy(collapseOutputOnKeyboard = on) } },
                    subtitle = stringResource(R.string.settings_collapse_output_summary))
            }

            FormSection(stringResource(R.string.settings_section_terminal)) {
                StepperRow(stringResource(R.string.settings_terminal_font_size), settings.terminalFontSizeSp, AppSettings.TERMINAL_FONT_SIZES) { delta ->
                    update { it.withTerminalFontSize(it.terminalFontSizeSp + delta) }
                }
                Hint(stringResource(R.string.settings_terminal_hint))
            }

            FormSection(stringResource(R.string.settings_section_git)) {
                NfTextField(settings.gitName, { value -> update { it.copy(gitName = value) } }, label = stringResource(R.string.settings_git_author_name), placeholder = stringResource(R.string.settings_git_author_name_placeholder))
                NfTextField(
                    settings.gitEmail,
                    { value -> update { it.copy(gitEmail = value) } },
                    label = stringResource(R.string.settings_git_author_email),
                    placeholder = "you@example.com",
                    supportingText = stringResource(R.string.settings_git_author_email_hint),
                    keyboardType = KeyboardType.Email,
                )
            }

            FormSection(stringResource(R.string.settings_section_repositories)) {
                PackageRepositories(settings.packageRepositories) { urls ->
                    update { it.copy(packageRepositories = urls) }
                    container.applyPackageRepositories(urls)
                }
            }

            FormSection(stringResource(R.string.settings_section_crash_reports)) {
                CrashReportList()
            }

            FormSection(stringResource(R.string.settings_section_about)) {
                InfoRow(stringResource(R.string.settings_about_version), "${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})")
                InfoRow(stringResource(R.string.settings_about_abi), container.abi.androidName)
                InfoRow("Android", "${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})")
                InfoRow(stringResource(R.string.settings_about_toolchain), if (container.toolchain.missingComponents().isEmpty()) stringResource(R.string.settings_toolchain_installed) else stringResource(R.string.settings_toolchain_not_installed))
                val links = LocalUriHandler.current
                Column {
                    AboutLink(stringResource(R.string.legal_licenses), stringResource(R.string.legal_licenses_summary), onOpenLicenses)
                    AboutLink(stringResource(R.string.legal_privacy), stringResource(R.string.legal_privacy_summary), onOpenPrivacy)
                    // Without a browser on the phone this throws; the address is on the row.
                    AboutLink(stringResource(R.string.legal_source_code), SOURCE_CODE_URL) { runCatching { links.openUri(SOURCE_CODE_URL) } }
                }
            }
            Spacer(Modifier.height(12.dp))
        }
    }
}

/**
 * App themes as a compact list collapsed to the current theme, like [EditorThemeList]: the full list
 * (dark ones first) opens on demand so it doesn't push the rest of Settings down.
 */
@Composable
private fun AppThemeList(selected: AppTheme, onSelect: (AppTheme) -> Unit) {
    var expanded by rememberSaveable { mutableStateOf(false) }
    Column {
        if (expanded) {
            val (dark, light) = remember { AppTheme.entries.partition { it.palette.isDark } }
            listOf(stringResource(R.string.common_dark) to dark, stringResource(R.string.common_light) to light).forEach { (group, themes) ->
                Hint(group)
                themes.forEach { theme -> AppThemeRow(theme, theme == selected, onClick = { onSelect(theme) }) }
            }
        } else {
            AppThemeRow(selected, selected = true, onClick = { expanded = true })
        }
        TextButton(onClick = { expanded = !expanded }) {
            Text(if (expanded) stringResource(R.string.common_show_fewer) else stringResource(R.string.settings_show_all_app_themes, AppTheme.entries.size))
        }
    }
}

@Composable
private fun AppThemeRow(theme: AppTheme, selected: Boolean, onClick: () -> Unit) {
    val palette = theme.palette
    Row(
        Modifier
            .fillMaxWidth()
            .clip(MaterialTheme.shapes.small)
            .clickable(onClick = onClick)
            .background(if (selected) MaterialTheme.colorScheme.primaryContainer else Color.Transparent)
            .heightIn(min = 36.dp)
            .padding(horizontal = 6.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        // Miniature window in the theme's own colors: side bar, then accent, secondary and muted text.
        Row(
            Modifier
                .width(132.dp)
                .height(22.dp)
                .clip(RoundedCornerShape(4.dp))
                .border(1.dp, palette.border, RoundedCornerShape(4.dp))
                .background(palette.background),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(Modifier.width(16.dp).fillMaxHeight().background(palette.panel))
            Spacer(Modifier.width(8.dp))
            Box(Modifier.width(30.dp).height(5.dp).background(palette.accent, CircleShape))
            Spacer(Modifier.width(5.dp))
            Box(Modifier.width(22.dp).height(5.dp).background(palette.secondary, CircleShape))
            Spacer(Modifier.width(5.dp))
            Box(Modifier.width(26.dp).height(5.dp).background(palette.textMuted, CircleShape))
        }
        Spacer(Modifier.width(12.dp))
        Text(theme.displayName, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        if (selected) Icon(Icons.Filled.Check, contentDescription = stringResource(R.string.common_selected), modifier = Modifier.size(16.dp), tint = MaterialTheme.colorScheme.primary)
    }
}

@Composable
private fun EditorThemeList(selected: EditorTheme, onSelect: (EditorTheme) -> Unit) {
    // Collapsed to the current theme by default: the full list is long.
    var expanded by rememberSaveable { mutableStateOf(false) }
    Column {
        if (expanded) {
            val (dark, light) = remember { EditorTheme.entries.partition { it.isDark } }
            listOf(stringResource(R.string.common_dark) to dark, stringResource(R.string.common_light) to light).forEach { (group, themes) ->
                Hint(group)
                themes.forEach { theme -> EditorThemeRow(theme, theme == selected, onClick = { onSelect(theme) }) }
            }
        } else {
            EditorThemeRow(selected, selected = true, onClick = { expanded = true })
        }
        TextButton(onClick = { expanded = !expanded }) {
            Text(if (expanded) stringResource(R.string.common_show_fewer) else stringResource(R.string.settings_show_all_editor_themes, EditorTheme.entries.size))
        }
    }
}

@Composable
private fun EditorThemeRow(theme: EditorTheme, selected: Boolean, onClick: () -> Unit) {
    val context = LocalContext.current
    // Theme files are 10-70 KB of JSON each: parse them off the main thread so expanding the list doesn't stutter.
    // produceState keeps its state across key changes, so a row reused for another theme (the collapsed row
    // after an app-theme switch) would keep the old colors: reset to the new theme's cache before loading.
    val colors by produceState(EditorThemePreviews.cached(theme), theme) {
        value = EditorThemePreviews.cached(theme)
            ?: withContext(Dispatchers.IO) { EditorThemePreviews.colors(context, theme) }
    }
    Row(
        Modifier
            .fillMaxWidth()
            .clip(MaterialTheme.shapes.small)
            .clickable(onClick = onClick)
            .background(if (selected) MaterialTheme.colorScheme.primaryContainer else Color.Transparent)
            .heightIn(min = 36.dp)
            .padding(horizontal = 6.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        // Code sample rendered with the theme's own colors.
        val preview = colors
        Row(
            Modifier
                .width(132.dp)
                .clip(RoundedCornerShape(4.dp))
                .background(preview?.let { Color(it.background) } ?: MaterialTheme.colorScheme.surfaceContainerHigh)
                .padding(horizontal = 6.dp, vertical = 3.dp),
        ) {
            val style = MaterialTheme.typography.labelSmall.copy(fontFamily = FontFamily.Monospace, fontSize = 11.sp)
            // Transparent text until the colors load keeps the row's height stable.
            fun color(argb: (EditorThemeColors) -> Int) = preview?.let { Color(argb(it)) } ?: Color.Transparent
            Text("int ", style = style, color = color { it.keyword })
            Text("x = ", style = style, color = color { it.foreground })
            Text("\"hi\"", style = style, color = color { it.string })
            Text(" //", style = style, color = color { it.comment })
        }
        Spacer(Modifier.width(12.dp))
        Text(theme.displayName, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        if (selected) Icon(Icons.Filled.Check, contentDescription = stringResource(R.string.common_selected), modifier = Modifier.size(16.dp), tint = MaterialTheme.colorScheme.primary)
    }
}

/**
 * Label with − value + buttons; denser than a slider and exact. [onStep] gets −1 or +1 and applies
 * it to the saved value, not to [value]: taps faster than the screen redraws would otherwise repeat
 * a value that is out of date.
 */
@Composable
private fun StepperRow(label: String, value: Int, range: IntRange, onStep: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = 40.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        Surface(
            shape = MaterialTheme.shapes.small,
            color = MaterialTheme.colorScheme.surfaceContainerHigh,
            border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                ToolbarIconButton(Icons.Filled.Remove, stringResource(R.string.settings_font_smaller), { onStep(-1) }, enabled = value > range.first)
                Text("$value sp", style = MaterialTheme.typography.labelLarge, modifier = Modifier.width(52.dp), textAlign = TextAlign.Center)
                ToolbarIconButton(Icons.Filled.Add, stringResource(R.string.settings_font_larger), { onStep(1) }, enabled = value < range.last)
            }
        }
    }
}

@Composable
private fun InfoRow(label: String, value: String) {
    Row(Modifier.fillMaxWidth().heightIn(min = 28.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        Text(value, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

/** An entry of About that opens another screen or page. */
@Composable
private fun AboutLink(title: String, summary: String, onClick: () -> Unit) {
    Column(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(vertical = 6.dp)) {
        Text(title, style = MaterialTheme.typography.bodyMedium)
        Text(summary, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

@Composable
private fun Hint(text: String) {
    Text(
        text,
        style = MaterialTheme.typography.labelSmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

/** Extra package indexes (index.json over HTTPS), searched after the bundled libraries. */
@Composable
private fun PackageRepositories(urls: List<String>, onChange: (List<String>) -> Unit) {
    var draft by remember { mutableStateOf("") }
    val trimmed = draft.trim()
    val error = when {
        trimmed.isEmpty() -> null
        !AppContainer.isRepositoryUrl(trimmed) -> stringResource(R.string.settings_repo_error_https)
        trimmed in urls -> stringResource(R.string.settings_repo_error_duplicate)
        else -> null
    }
    Hint(stringResource(R.string.settings_repo_warning))
    urls.forEach { url ->
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                url,
                style = MaterialTheme.typography.bodySmall,
                fontFamily = FontFamily.Monospace,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            ToolbarIconButton(Icons.Filled.Remove, stringResource(R.string.settings_repo_remove, url), onClick = { onChange(urls - url) })
        }
    }
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        NfTextField(
            draft,
            { draft = it },
            modifier = Modifier.weight(1f),
            placeholder = "https://example.org/packages/index.json",
            error = error,
            monospace = true,
            keyboardType = KeyboardType.Uri,
        )
        ToolbarIconButton(Icons.Filled.Add, stringResource(R.string.settings_repo_add), onClick = {
            if (trimmed.isNotEmpty() && error == null) { onChange(urls + trimmed); draft = "" }
        })
    }
}
