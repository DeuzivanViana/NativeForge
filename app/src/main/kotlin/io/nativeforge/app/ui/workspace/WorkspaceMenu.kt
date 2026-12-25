package io.nativeforge.app.ui.workspace

import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.Article
import androidx.compose.material.icons.automirrored.outlined.FormatAlignLeft
import androidx.compose.material.icons.automirrored.outlined.FormatIndentIncrease
import androidx.compose.material.icons.automirrored.outlined.ManageSearch
import androidx.compose.material.icons.automirrored.outlined.NoteAdd
import androidx.compose.material.icons.automirrored.outlined.PlaylistPlay
import androidx.compose.material.icons.automirrored.outlined.Shortcut
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Search
import androidx.compose.material.icons.outlined.CallToAction
import androidx.compose.material.icons.outlined.Checklist
import androidx.compose.material.icons.outlined.DriveFileRenameOutline
import androidx.compose.material.icons.outlined.Extension
import androidx.compose.material.icons.outlined.FileOpen
import androidx.compose.material.icons.outlined.FileUpload
import androidx.compose.material.icons.outlined.FindReplace
import androidx.compose.material.icons.outlined.Inventory2
import androidx.compose.material.icons.outlined.Lock
import androidx.compose.material.icons.outlined.Refresh
import androidx.compose.material.icons.outlined.Settings
import androidx.compose.material.icons.outlined.Terminal
import androidx.compose.material.icons.outlined.Tune
import androidx.compose.material.icons.outlined.VerticalSplit
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.app.ui.workspace.commands.WorkspaceCommand
import io.nativeforge.core.ui.component.SectionHeader
import io.nativeforge.core.ui.component.SystemBarIconsFollowTheme

/** One action of the workspace menu. [checked] is null for plain actions and the current value for switches. */
internal data class MenuEntry(
    val command: WorkspaceCommand,
    @StringRes val label: Int,
    val icon: ImageVector,
    val checked: Boolean? = null,
)

internal data class MenuGroup(@StringRes val title: Int, val entries: List<MenuEntry>)

/** The workspace menu: [quick] actions as tiles at the top, everything else in named [groups]. */
internal data class WorkspaceMenu(val quick: List<MenuEntry>, val groups: List<MenuGroup>)

/** The menu for the current [state]; [hasTargets] adds what only projects with several programs and tests use. */
internal fun workspaceMenu(state: WorkspaceUiState, hasTargets: Boolean) = WorkspaceMenu(
    quick = listOf(
        MenuEntry(WorkspaceCommand.QUICK_OPEN, R.string.workspace_menu_go_to_file, Icons.Outlined.FileOpen),
        MenuEntry(WorkspaceCommand.REPLACE, R.string.workspace_menu_find_replace, Icons.Outlined.FindReplace),
        MenuEntry(WorkspaceCommand.SEARCH_IN_PROJECT, R.string.workspace_menu_search_project, Icons.AutoMirrored.Outlined.ManageSearch),
        MenuEntry(WorkspaceCommand.NEW_FILE, R.string.workspace_new_file, Icons.AutoMirrored.Outlined.NoteAdd),
    ),
    groups = listOf(
        MenuGroup(
            R.string.workspace_menu_group_code,
            listOf(
                MenuEntry(WorkspaceCommand.FORMAT, R.string.workspace_menu_format, Icons.AutoMirrored.Outlined.FormatAlignLeft),
                MenuEntry(WorkspaceCommand.GO_TO_DEFINITION, R.string.workspace_menu_go_to_definition, Icons.AutoMirrored.Outlined.Shortcut),
                MenuEntry(WorkspaceCommand.RENAME, R.string.workspace_menu_rename_symbol, Icons.Outlined.DriveFileRenameOutline),
                MenuEntry(WorkspaceCommand.REANALYZE, R.string.workspace_menu_reanalyze, Icons.Outlined.Refresh),
                MenuEntry(WorkspaceCommand.TAB_WIDTH, R.string.settings_tab_width, Icons.AutoMirrored.Outlined.FormatIndentIncrease),
            ),
        ),
        MenuGroup(
            R.string.workspace_menu_group_build,
            buildList {
                add(MenuEntry(WorkspaceCommand.BUILD_SETTINGS, R.string.workspace_menu_build_settings, Icons.Outlined.Tune))
                add(MenuEntry(WorkspaceCommand.LIBRARIES, R.string.workspace_menu_libraries, Icons.Outlined.Extension))
                if (hasTargets) {
                    add(MenuEntry(WorkspaceCommand.CHOOSE_PROGRAM, R.string.workspace_menu_choose_program, Icons.AutoMirrored.Outlined.PlaylistPlay))
                    add(MenuEntry(WorkspaceCommand.RUN_TESTS, R.string.workspace_menu_run_tests, Icons.Outlined.Checklist))
                }
            },
        ),
        MenuGroup(
            R.string.workspace_menu_group_view,
            listOf(
                MenuEntry(WorkspaceCommand.SPLIT_EDITOR, R.string.workspace_menu_split, Icons.Outlined.VerticalSplit, checked = state.splitOpen),
                MenuEntry(WorkspaceCommand.TOGGLE_PANEL, R.string.workspace_menu_output, Icons.Outlined.CallToAction, checked = state.panelVisible),
                MenuEntry(WorkspaceCommand.TOGGLE_READ_ONLY, R.string.workspace_menu_read_only, Icons.Outlined.Lock, checked = state.readOnly),
                MenuEntry(WorkspaceCommand.PROGRAM_LOG, R.string.workspace_menu_program_log, Icons.AutoMirrored.Outlined.Article),
            ),
        ),
        MenuGroup(
            R.string.workspace_menu_group_tools,
            listOf(
                MenuEntry(WorkspaceCommand.TERMINAL, R.string.common_terminal, Icons.Outlined.Terminal),
                MenuEntry(WorkspaceCommand.PACKAGES, R.string.common_packages, Icons.Outlined.Inventory2),
                MenuEntry(WorkspaceCommand.EXPORT, R.string.workspace_menu_export, Icons.Outlined.FileUpload),
                MenuEntry(WorkspaceCommand.SETTINGS, R.string.settings_title, Icons.Outlined.Settings),
            ),
        ),
    ),
)

/** The workspace menu as a sheet at the bottom of the screen, in reach of the thumb. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
internal fun WorkspaceMenuSheet(menu: WorkspaceMenu, onCommand: (WorkspaceCommand) -> Unit, onDismiss: () -> Unit) {
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        sheetMaxWidth = 720.dp,
        shape = RoundedCornerShape(topStart = 12.dp, topEnd = 12.dp),
        containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
        contentColor = MaterialTheme.colorScheme.onSurface,
        dragHandle = {
            Box(Modifier.padding(vertical = 8.dp).size(width = 28.dp, height = 3.dp).background(MaterialTheme.colorScheme.outlineVariant, RoundedCornerShape(50)))
        },
    ) {
        SystemBarIconsFollowTheme()
        WorkspaceMenuContent(menu, onCommand = { command -> onDismiss(); onCommand(command) })
    }
}

@Composable
internal fun WorkspaceMenuContent(menu: WorkspaceMenu, onCommand: (WorkspaceCommand) -> Unit, modifier: Modifier = Modifier) {
    BoxWithConstraints(modifier.fillMaxWidth()) {
        // Tablets and landscape phones fit a whole group on one line.
        val columns = if (maxWidth >= 560.dp) 4 else 2
        Column(Modifier.verticalScroll(rememberScrollState()).padding(start = 12.dp, end = 12.dp, bottom = 12.dp)) {
            CommandSearch(onClick = { onCommand(WorkspaceCommand.COMMAND_PALETTE) })
            Spacer(Modifier.height(8.dp))
            Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                menu.quick.forEach { entry -> QuickTile(entry, Modifier.weight(1f).fillMaxHeight()) { onCommand(entry.command) } }
            }
            menu.groups.forEach { group ->
                Spacer(Modifier.height(4.dp))
                SectionHeader(stringResource(group.title))
                group.entries.chunked(columns).forEach { row ->
                    Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min)) {
                        row.forEach { entry -> MenuCell(entry, Modifier.weight(1f).fillMaxHeight()) { onCommand(entry.command) } }
                        repeat(columns - row.size) { Spacer(Modifier.weight(1f)) }
                    }
                }
            }
        }
    }
}

/** Looks like a search field; opens the command palette, which filters every command. */
@Composable
private fun CommandSearch(onClick: () -> Unit) {
    val muted = MaterialTheme.colorScheme.onSurfaceVariant
    Row(
        Modifier
            .fillMaxWidth()
            .clip(MaterialTheme.shapes.small)
            .border(1.dp, MaterialTheme.colorScheme.outlineVariant, MaterialTheme.shapes.small)
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = 44.dp)
            .padding(horizontal = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(Icons.Filled.Search, contentDescription = null, tint = muted, modifier = Modifier.size(20.dp))
        Spacer(Modifier.width(10.dp))
        Text(stringResource(R.string.workspace_menu_search_commands), style = MaterialTheme.typography.bodyMedium, color = muted)
    }
}

@Composable
private fun QuickTile(entry: MenuEntry, modifier: Modifier, onClick: () -> Unit) {
    Column(
        modifier
            .clip(MaterialTheme.shapes.small)
            .background(MaterialTheme.colorScheme.surfaceContainerHigh)
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = 68.dp)
            .padding(horizontal = 4.dp, vertical = 8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Icon(entry.icon, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(22.dp))
        Spacer(Modifier.height(4.dp))
        Text(
            stringResource(entry.label),
            style = MaterialTheme.typography.labelSmall,
            textAlign = TextAlign.Center,
            maxLines = 2,
            overflow = TextOverflow.Ellipsis,
        )
    }
}

/** Icon and label; a switch that is on is highlighted and has a check mark. */
@Composable
private fun MenuCell(entry: MenuEntry, modifier: Modifier, onClick: () -> Unit) {
    val on = entry.checked == true
    val action = if (entry.checked == null) {
        Modifier.clickable(role = Role.Button, onClick = onClick)
    } else {
        Modifier.toggleable(value = on, role = Role.Switch, onValueChange = { onClick() })
    }
    Row(
        modifier
            .clip(MaterialTheme.shapes.small)
            .background(if (on) MaterialTheme.colorScheme.primaryContainer else Color.Transparent)
            .then(action)
            .heightIn(min = 44.dp)
            .padding(horizontal = 12.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val tint = if (on) MaterialTheme.colorScheme.onPrimaryContainer else MaterialTheme.colorScheme.onSurfaceVariant
        Icon(entry.icon, contentDescription = null, tint = tint, modifier = Modifier.size(20.dp))
        Spacer(Modifier.width(10.dp))
        Text(
            stringResource(entry.label),
            style = MaterialTheme.typography.bodyMedium,
            color = if (on) MaterialTheme.colorScheme.onPrimaryContainer else MaterialTheme.colorScheme.onSurface,
            maxLines = 2,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )
        if (on) Icon(Icons.Filled.Check, contentDescription = null, tint = tint, modifier = Modifier.size(16.dp))
    }
}
