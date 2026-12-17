package io.nativeforge.app.ui.home

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.CMakeGenerator
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.ui.component.Tag
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.LocalAppPalette
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.TimeUnit

/**
 * One project in the home list: its badge (chosen or by runtime), name, a few tags (language, build system,
 * libraries) and a muted line with files, last edit and git branch. Its menu opens, changes the
 * icon and colour, turns read-only mode on or off, duplicates it, exports the source as a .zip (save or
 * share) and deletes or forgets the project. A lock after the name marks a read-only project.
 */
@Composable
fun ProjectCard(
    summary: ProjectSummary,
    onOpen: () -> Unit,
    onDelete: () -> Unit,
    onSaveZip: () -> Unit = {},
    onShareZip: () -> Unit = {},
    onAppearance: () -> Unit = {},
    onWidget: () -> Unit = {},
    onDuplicate: () -> Unit = {},
    onToggleReadOnly: () -> Unit = {},
) {
    val config = summary.project.config
    val colors = MaterialTheme.colorScheme
    val palette = LocalAppPalette.current
    var menuOpen by remember { mutableStateOf(false) }
    Surface(
        shape = MaterialTheme.shapes.medium,
        color = colors.surfaceContainerLow,
        border = BorderStroke(1.dp, colors.outlineVariant),
        modifier = Modifier.fillMaxWidth().clickable(onClick = onOpen),
    ) {
        Row(Modifier.padding(start = 10.dp, top = 8.dp, bottom = 8.dp, end = 2.dp), verticalAlignment = Alignment.CenterVertically) {
            ProjectBadge(config.appearance, config.runtime, summary.project.name)
            Spacer(Modifier.width(10.dp))
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        summary.project.name,
                        style = MaterialTheme.typography.titleSmall,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f, fill = false),
                    )
                    if (config.readOnly) {
                        Spacer(Modifier.width(4.dp))
                        Icon(Icons.Filled.Lock, contentDescription = stringResource(R.string.home_project_read_only), tint = colors.onSurfaceVariant, modifier = Modifier.size(13.dp))
                    }
                    Spacer(Modifier.width(6.dp))
                    Tag(if (config.language == Language.C) "C" else "C++", color = palette.secondary)
                    Spacer(Modifier.width(4.dp))
                    Tag(buildLabel(config.buildSystem, config.cmakeGenerator), color = palette.tertiary)
                }
                if (config.packages.isNotEmpty()) {
                    Text(
                        config.packages.joinToString(" · "),
                        style = MaterialTheme.typography.labelSmall,
                        color = colors.primary,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                if (summary.project.isExternal) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Filled.FolderOpen, contentDescription = stringResource(R.string.home_project_external), tint = colors.onSurfaceVariant, modifier = Modifier.size(12.dp))
                        Spacer(Modifier.width(4.dp))
                        Text(
                            summary.project.root.path.removePrefix("/storage/emulated/0/"),
                            style = MaterialTheme.typography.labelSmall,
                            color = colors.onSurfaceVariant,
                            maxLines = 1,
                            overflow = TextOverflow.StartEllipsis,
                        )
                    }
                }
                Text(
                    detailLine(summary),
                    style = MaterialTheme.typography.labelSmall,
                    color = colors.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Box {
                ToolbarIconButton(Icons.Filled.MoreVert, stringResource(R.string.home_project_actions), { menuOpen = true })
                DropdownMenu(expanded = menuOpen, onDismissRequest = { menuOpen = false }) {
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.action_open), style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; onOpen() },
                        modifier = Modifier.height(36.dp),
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.home_project_appearance), style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; onAppearance() },
                        modifier = Modifier.height(36.dp),
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.home_project_widget), style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; onWidget() },
                        modifier = Modifier.height(36.dp),
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.home_duplicate), style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; onDuplicate() },
                        modifier = Modifier.height(36.dp),
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.home_project_read_only), style = MaterialTheme.typography.bodyMedium) },
                        trailingIcon = if (config.readOnly) {
                            { Icon(Icons.Filled.Check, contentDescription = null, modifier = Modifier.size(18.dp)) }
                        } else {
                            null
                        },
                        onClick = { menuOpen = false; onToggleReadOnly() },
                        modifier = Modifier.height(36.dp),
                    )
                    // The source only, to keep in a file manager or send to someone.
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.home_save_zip), style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; onSaveZip() },
                        modifier = Modifier.height(36.dp),
                    )
                    DropdownMenuItem(
                        text = { Text(stringResource(R.string.home_share_zip), style = MaterialTheme.typography.bodyMedium) },
                        onClick = { menuOpen = false; onShareZip() },
                        modifier = Modifier.height(36.dp),
                    )
                    DropdownMenuItem(
                        text = {
                            if (summary.project.isExternal) {
                                Text(stringResource(R.string.home_remove_from_list), style = MaterialTheme.typography.bodyMedium)
                            } else {
                                Text(stringResource(R.string.action_delete), style = MaterialTheme.typography.bodyMedium, color = colors.error)
                            }
                        },
                        onClick = { menuOpen = false; onDelete() },
                        modifier = Modifier.height(36.dp),
                    )
                }
            }
        }
    }
}

@Composable
private fun buildLabel(kind: BuildSystemKind, generator: CMakeGenerator): String = when (kind) {
    BuildSystemKind.SINGLE -> stringResource(R.string.home_build_builtin)
    BuildSystemKind.CMAKE -> if (generator == CMakeGenerator.NINJA) "CMake" else "CMake·Make"
    BuildSystemKind.MAKE -> "Make"
    BuildSystemKind.NINJA -> "Ninja"
    BuildSystemKind.MESON -> "Meson"
}

@Composable
private fun detailLine(summary: ProjectSummary): String = buildList {
    add(pluralStringResource(R.plurals.home_source_count, summary.sourceFiles, summary.sourceFiles))
    add(stringResource(R.string.home_edited, relativeTime(summary.modifiedMillis)))
    summary.branch?.let { add("⎇ $it" + if (summary.changes > 0) " +${summary.changes}" else "") }
}.joinToString("  ·  ")

/** "just now", "5 min ago", "3 h ago", "yesterday", "4 days ago" or a date. */
@Composable
internal fun relativeTime(millis: Long, now: Long = System.currentTimeMillis()): String {
    val elapsed = (now - millis).coerceAtLeast(0)
    return when {
        elapsed < TimeUnit.MINUTES.toMillis(1) -> stringResource(R.string.home_time_just_now)
        elapsed < TimeUnit.HOURS.toMillis(1) -> stringResource(R.string.home_time_minutes_ago, TimeUnit.MILLISECONDS.toMinutes(elapsed))
        elapsed < TimeUnit.DAYS.toMillis(1) -> stringResource(R.string.home_time_hours_ago, TimeUnit.MILLISECONDS.toHours(elapsed))
        elapsed < TimeUnit.DAYS.toMillis(2) -> stringResource(R.string.home_time_yesterday)
        elapsed < TimeUnit.DAYS.toMillis(7) -> pluralStringResource(R.plurals.home_time_days_ago, TimeUnit.MILLISECONDS.toDays(elapsed).toInt(), TimeUnit.MILLISECONDS.toDays(elapsed))
        else -> SimpleDateFormat("d MMM yyyy", Locale.getDefault()).format(Date(millis))
    }
}
