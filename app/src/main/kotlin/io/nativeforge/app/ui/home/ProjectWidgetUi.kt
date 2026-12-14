package io.nativeforge.app.ui.home

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.OutlinedButton
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.height
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.nativeforge.app.R
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.widget.ProjectWidgetViews
import io.nativeforge.app.widget.WidgetImages
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectIcon
import io.nativeforge.core.project.widget.ProjectWidgetLook
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.NfDialog
import kotlinx.coroutines.withContext

/**
 * A project's home screen widget: a preview, its image (the project's icon and colour, or a
 * picked picture) and "Add to home screen" when the launcher can place widgets for apps.
 */
@Composable
fun ProjectWidgetDialog(
    project: Project,
    imageVersion: Int,
    canPin: Boolean,
    onPickImage: () -> Unit,
    onUseIcon: () -> Unit,
    onAddToHomeScreen: () -> Unit,
    onDismiss: () -> Unit,
) {
    val container = appContainer()
    val look by produceState<ProjectWidgetLook?>(null, project, imageVersion) {
        value = withContext(container.dispatchers.io) { ProjectWidgetLook.of(project) }
    }
    val image by produceState<ImageBitmap?>(null, look?.image, imageVersion) {
        val file = look?.image
        value = if (file == null) null else withContext(container.dispatchers.io) { WidgetImages.round(file, 192)?.asImageBitmap() }
    }
    val custom = project.config.widget.image != null
    NfDialog(
        title = stringResource(R.string.widget_dialog_title),
        subtitle = project.name,
        onDismiss = onDismiss,
        maxWidth = 460.dp,
        actions = {
            DialogSecondaryButton(stringResource(R.string.action_close), onDismiss)
            if (canPin) DialogPrimaryButton(stringResource(R.string.widget_add_to_home), onAddToHomeScreen)
        },
    ) {
        Column(
            Modifier.verticalScroll(rememberScrollState()).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                WidgetPreview(look, image)
                Spacer(Modifier.width(14.dp))
                Text(
                    stringResource(R.string.widget_dialog_summary),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.weight(1f),
                )
            }
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                FieldLabel(stringResource(R.string.widget_dialog_image))
                Text(
                    when {
                        !custom -> stringResource(R.string.widget_image_project_icon)
                        look != null && look?.image == null -> stringResource(R.string.widget_image_unreadable, project.config.widget.image.orEmpty())
                        else -> stringResource(R.string.widget_image_custom, project.config.widget.image.orEmpty())
                    },
                    style = MaterialTheme.typography.bodySmall,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    SmallButton(stringResource(R.string.widget_choose_image), onClick = onPickImage)
                    if (custom) SmallButton(stringResource(R.string.widget_use_project_icon), outlined = true, onClick = onUseIcon)
                }
            }
            if (!canPin) {
                Text(
                    stringResource(R.string.widget_add_manually),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}

/** The widget as the launcher draws it ([R.layout.widget_project]) on a dark wallpaper. */
@Composable
private fun WidgetPreview(look: ProjectWidgetLook?, image: ImageBitmap?) {
    Box(
        Modifier
            .size(width = 92.dp, height = 104.dp)
            .clip(MaterialTheme.shapes.small)
            .background(Brush.verticalGradient(listOf(Color(0xFF1F2937), Color(0xFF0B1220)))),
        contentAlignment = Alignment.Center,
    ) {
        if (look == null) return@Box
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Box(Modifier.size(52.dp), contentAlignment = Alignment.Center) {
                if (image != null) {
                    Image(image, contentDescription = null, modifier = Modifier.size(52.dp))
                } else {
                    Box(Modifier.size(52.dp).clip(CircleShape).background(Color(look.argb)))
                    if (look.icon == ProjectIcon.INITIALS) {
                        Text(look.initials, color = Color.White, fontWeight = FontWeight.Bold, fontSize = 19.sp, maxLines = 1)
                    } else {
                        Icon(painterResource(ProjectWidgetViews.iconResource(look.icon)), contentDescription = null, tint = Color.White, modifier = Modifier.size(28.dp))
                    }
                }
            }
            Text(
                look.label,
                color = Color.White,
                fontSize = 12.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(top = 4.dp, start = 4.dp, end = 4.dp).fillMaxWidth(),
            )
        }
    }
}

@Composable
private fun SmallButton(text: String, outlined: Boolean = false, onClick: () -> Unit) {
    val padding = PaddingValues(horizontal = 12.dp, vertical = 0.dp)
    val label: @Composable () -> Unit = { Text(text, style = MaterialTheme.typography.labelLarge, maxLines = 1, softWrap = false) }
    if (outlined) {
        OutlinedButton(onClick = onClick, shape = MaterialTheme.shapes.small, contentPadding = padding, modifier = Modifier.height(32.dp)) { label() }
    } else {
        Button(onClick = onClick, shape = MaterialTheme.shapes.small, contentPadding = padding, modifier = Modifier.height(32.dp)) { label() }
    }
}
