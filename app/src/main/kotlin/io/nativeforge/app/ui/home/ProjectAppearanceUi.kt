package io.nativeforge.app.ui.home

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.MenuBook
import androidx.compose.material.icons.filled.Android
import androidx.compose.material.icons.filled.Bluetooth
import androidx.compose.material.icons.filled.Bolt
import androidx.compose.material.icons.filled.Brush
import androidx.compose.material.icons.filled.BugReport
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Calculate
import androidx.compose.material.icons.filled.CameraAlt
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.Code
import androidx.compose.material.icons.filled.Extension
import androidx.compose.material.icons.filled.Favorite
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.Layers
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.Memory
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Nfc
import androidx.compose.material.icons.filled.Palette
import androidx.compose.material.icons.filled.Public
import androidx.compose.material.icons.filled.RocketLaunch
import androidx.compose.material.icons.filled.Science
import androidx.compose.material.icons.filled.Speed
import androidx.compose.material.icons.filled.SportsEsports
import androidx.compose.material.icons.filled.Star
import androidx.compose.material.icons.filled.Storage
import androidx.compose.material.icons.filled.Terminal
import androidx.compose.material.icons.filled.Terrain
import androidx.compose.material.icons.filled.VideogameAsset
import androidx.compose.material.icons.filled.ViewInAr
import androidx.compose.material.icons.filled.Widgets
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.nativeforge.app.R
import io.nativeforge.core.project.model.ProjectAppearance
import io.nativeforge.core.project.model.ProjectColor
import io.nativeforge.core.project.model.ProjectIcon
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.theme.LocalAppPalette

/** The drawable of each [ProjectIcon]; [ProjectIcon.INITIALS] is drawn as text instead. */
internal fun ProjectIcon.vector(): ImageVector = when (this) {
    ProjectIcon.TERMINAL, ProjectIcon.INITIALS -> Icons.Filled.Terminal
    ProjectIcon.LAYERS -> Icons.Filled.Layers
    ProjectIcon.GAMEPAD -> Icons.Filled.SportsEsports
    ProjectIcon.CODE -> Icons.Filled.Code
    ProjectIcon.CHIP -> Icons.Filled.Memory
    ProjectIcon.BUG -> Icons.Filled.BugReport
    ProjectIcon.SCIENCE -> Icons.Filled.Science
    ProjectIcon.ROCKET -> Icons.Filled.RocketLaunch
    ProjectIcon.CONTROLLER -> Icons.Filled.VideogameAsset
    ProjectIcon.CUBE -> Icons.Filled.ViewInAr
    ProjectIcon.BRUSH -> Icons.Filled.Brush
    ProjectIcon.PALETTE -> Icons.Filled.Palette
    ProjectIcon.MUSIC -> Icons.Filled.MusicNote
    ProjectIcon.CAMERA -> Icons.Filled.CameraAlt
    ProjectIcon.GLOBE -> Icons.Filled.Public
    ProjectIcon.DATABASE -> Icons.Filled.Storage
    ProjectIcon.CALCULATOR -> Icons.Filled.Calculate
    ProjectIcon.WRENCH -> Icons.Filled.Build
    ProjectIcon.BOLT -> Icons.Filled.Bolt
    ProjectIcon.STAR -> Icons.Filled.Star
    ProjectIcon.HEART -> Icons.Filled.Favorite
    ProjectIcon.TERRAIN -> Icons.Filled.Terrain
    ProjectIcon.SPEED -> Icons.Filled.Speed
    ProjectIcon.WIDGETS -> Icons.Filled.Widgets
    ProjectIcon.BOOK -> Icons.AutoMirrored.Filled.MenuBook
    ProjectIcon.LOCK -> Icons.Filled.Lock
    ProjectIcon.PUZZLE -> Icons.Filled.Extension
    ProjectIcon.NFC -> Icons.Filled.Nfc
    ProjectIcon.BLUETOOTH -> Icons.Filled.Bluetooth
    ProjectIcon.FOLDER -> Icons.Filled.Folder
    ProjectIcon.ANDROID -> Icons.Filled.Android
}

internal fun ProjectColor.color(): Color = Color(argb)

/** The colour the project list has always used for each runtime, from the current theme. */
@Composable
internal fun automaticTint(runtime: RuntimeKind): Color {
    val palette = LocalAppPalette.current
    return when (runtime) {
        RuntimeKind.CONSOLE -> palette.success
        RuntimeKind.SDL3, RuntimeKind.SDL2 -> palette.secondary
        RuntimeKind.NATIVE_ACTIVITY -> palette.accent
    }
}

@Composable
internal fun projectTint(appearance: ProjectAppearance, runtime: RuntimeKind): Color =
    appearance.chosenColor?.color() ?: automaticTint(runtime)

/** The square badge of a project: its icon (or initials) on a faint wash of its colour. */
@Composable
fun ProjectBadge(
    appearance: ProjectAppearance,
    runtime: RuntimeKind,
    name: String,
    modifier: Modifier = Modifier,
    size: Dp = 36.dp,
) {
    val tint = projectTint(appearance, runtime)
    val icon = appearance.iconFor(runtime)
    Surface(shape = MaterialTheme.shapes.small, color = tint.copy(alpha = 0.14f), modifier = modifier.size(size)) {
        Box(contentAlignment = Alignment.Center) {
            if (icon == ProjectIcon.INITIALS) {
                Text(
                    ProjectAppearance.initials(name),
                    color = tint,
                    fontWeight = FontWeight.Bold,
                    fontSize = (size.value * 0.38f).sp,
                    maxLines = 1,
                )
            } else {
                Icon(icon.vector(), contentDescription = null, tint = tint, modifier = Modifier.size(size * 0.56f))
            }
        }
    }
}

/**
 * Picks the icon and colour of a project, with a live preview. Each part has an Automatic
 * choice (the runtime's icon, the theme's colour), which is also what Reset goes back to.
 */
@Composable
fun ProjectAppearanceDialog(
    name: String,
    runtime: RuntimeKind,
    initial: ProjectAppearance,
    onDismiss: () -> Unit,
    onConfirm: (ProjectAppearance) -> Unit,
) {
    var iconId by rememberSaveable { mutableStateOf(initial.chosenIcon?.id ?: ProjectAppearance.AUTO) }
    var colorId by rememberSaveable { mutableStateOf(initial.chosenColor?.id ?: ProjectAppearance.AUTO) }
    val appearance = ProjectAppearance(icon = iconId, color = colorId)
    val tint = projectTint(appearance, runtime)
    NfDialog(
        title = stringResource(R.string.project_appearance_title),
        subtitle = name,
        onDismiss = onDismiss,
        maxWidth = 480.dp,
        actions = {
            DialogSecondaryButton(
                stringResource(R.string.project_appearance_reset),
                onClick = {
                    iconId = ProjectAppearance.AUTO
                    colorId = ProjectAppearance.AUTO
                },
            )
            DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
            DialogPrimaryButton(stringResource(R.string.project_appearance_apply), onClick = { onConfirm(appearance) })
        },
    ) {
        Column(
            Modifier.verticalScroll(rememberScrollState()).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                ProjectBadge(appearance, runtime, name, size = 48.dp)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text(name, style = MaterialTheme.typography.titleSmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(
                        if (appearance.isAutomatic) stringResource(R.string.project_appearance_automatic_hint) else stringResource(R.string.project_appearance_custom_hint),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
            Column {
                FieldLabel(stringResource(R.string.project_appearance_icon))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    val automatic = stringResource(R.string.project_appearance_automatic)
                    IconCell(
                        description = automatic,
                        selected = appearance.chosenIcon == null,
                        tint = tint,
                        onClick = { iconId = ProjectAppearance.AUTO },
                    ) { AutoLabel(tint) }
                    ProjectIcon.entries.forEach { icon ->
                        IconCell(
                            description = icon.id,
                            selected = appearance.chosenIcon == icon,
                            tint = tint,
                            onClick = { iconId = icon.id },
                        ) {
                            if (icon == ProjectIcon.INITIALS) {
                                Text(ProjectAppearance.initials(name), color = tint, fontWeight = FontWeight.Bold, fontSize = 13.sp, maxLines = 1)
                            } else {
                                Icon(icon.vector(), contentDescription = null, tint = tint, modifier = Modifier.size(20.dp))
                            }
                        }
                    }
                }
            }
            Column {
                FieldLabel(stringResource(R.string.project_appearance_color))
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Swatch(
                        color = automaticTint(runtime),
                        description = stringResource(R.string.project_appearance_automatic),
                        selected = appearance.chosenColor == null,
                        onClick = { colorId = ProjectAppearance.AUTO },
                        automatic = true,
                    )
                    ProjectColor.entries.forEach { color ->
                        Swatch(
                            color = color.color(),
                            description = color.id,
                            selected = appearance.chosenColor == color,
                            onClick = { colorId = color.id },
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun AutoLabel(tint: Color) {
    Text(stringResource(R.string.project_appearance_auto_short), color = tint, fontWeight = FontWeight.Bold, fontSize = 9.sp, maxLines = 1)
}

@Composable
private fun IconCell(
    description: String,
    selected: Boolean,
    tint: Color,
    onClick: () -> Unit,
    content: @Composable () -> Unit,
) {
    val colors = MaterialTheme.colorScheme
    Surface(
        shape = MaterialTheme.shapes.small,
        color = if (selected) tint.copy(alpha = 0.18f) else colors.surfaceContainer,
        border = BorderStroke(if (selected) 2.dp else 1.dp, if (selected) tint else colors.outlineVariant),
        modifier = Modifier
            .size(40.dp)
            .semantics { contentDescription = description; this.selected = selected }
            .clickable(role = Role.RadioButton, onClick = onClick),
    ) {
        Box(contentAlignment = Alignment.Center) { content() }
    }
}

@Composable
private fun Swatch(color: Color, description: String, selected: Boolean, onClick: () -> Unit, automatic: Boolean = false) {
    val ring = MaterialTheme.colorScheme.onSurface
    Box(
        Modifier
            .size(34.dp)
            .semantics { contentDescription = description; this.selected = selected }
            .clip(CircleShape)
            .clickable(role = Role.RadioButton, onClick = onClick)
            .border(BorderStroke(2.dp, if (selected) ring else Color.Transparent), CircleShape)
            .padding(4.dp)
            .background(color, CircleShape),
        contentAlignment = Alignment.Center,
    ) {
        when {
            selected -> Icon(Icons.Filled.Check, contentDescription = null, tint = Color.White, modifier = Modifier.size(16.dp))
            automatic -> Text(stringResource(R.string.project_appearance_auto_letter), color = Color.White, fontWeight = FontWeight.Bold, fontSize = 11.sp)
        }
    }
}
