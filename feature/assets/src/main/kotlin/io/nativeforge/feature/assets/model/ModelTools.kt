package io.nativeforge.feature.assets.model

import androidx.annotation.StringRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Checkbox
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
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
import io.nativeforge.core.assets.CameraPreset
import io.nativeforge.core.assets.Mesh
import io.nativeforge.core.assets.MeshInspector
import io.nativeforge.core.assets.MeshReport
import io.nativeforge.feature.assets.R

/** The menus under the model. Tapping the open one closes it, which leaves the screen to the model. */
private enum class Tool(@StringRes val label: Int) {
    VIEW(R.string.assets_tool_view),
    SCENE(R.string.assets_tool_scene),
    PARTS(R.string.assets_tool_parts),
    INFO(R.string.assets_tool_info),
}

@Composable
internal fun ModelTools(
    mesh: Mesh,
    report: MeshReport?,
    textures: Map<Int, TextureStatus>,
    options: ModelViewOptions,
    onOptions: (ModelViewOptions) -> Unit,
    onLook: (CameraPreset) -> Unit,
    onReset: () -> Unit,
) {
    var open by remember { mutableStateOf<Tool?>(null) }
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp)) {
        val panel = Modifier.fillMaxWidth().heightIn(max = PANEL_HEIGHT)
        when (open) {
            Tool.VIEW -> ViewPanel(mesh, options, onOptions, panel.verticalScroll(rememberScrollState()))
            Tool.SCENE -> ScenePanel(options, onOptions, onLook, panel.verticalScroll(rememberScrollState()))
            Tool.PARTS -> PartsPanel(mesh, options, onOptions, panel)
            Tool.INFO -> InfoPanel(mesh, report, textures, panel.verticalScroll(rememberScrollState()))
            null -> Hint(
                pluralStringResource(R.plurals.assets_triangle_count, mesh.triangleCount, mesh.triangleCount) + " · " + stringResource(R.string.assets_model_hint),
                Modifier.padding(top = 6.dp),
            )
        }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Row(Modifier.weight(1f).horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Tool.entries.forEach { tool -> Choice(stringResource(tool.label), selected = open == tool) { open = tool.takeIf { it != open } } }
            }
            IconButton(onClick = onReset) { Icon(Icons.Filled.Refresh, contentDescription = stringResource(R.string.assets_reset_view)) }
        }
    }
}

@Composable
private fun ViewPanel(mesh: Mesh, options: ModelViewOptions, onOptions: (ModelViewOptions) -> Unit, modifier: Modifier) {
    Column(modifier) {
        Title(R.string.assets_section_surface)
        Choices {
            Shading.entries.forEach { shading ->
                Choice(
                    stringResource(shading.label),
                    selected = options.shading == shading,
                    enabled = shading != Shading.UV || mesh.texCoords != null,
                ) { onOptions(options.copy(shading = shading)) }
            }
        }
        Title(R.string.assets_section_overlays)
        Choices {
            Choice(stringResource(R.string.assets_wireframe), options.wireframe) { onOptions(options.copy(wireframe = !options.wireframe)) }
            Choice(stringResource(R.string.assets_grid), options.grid) { onOptions(options.copy(grid = !options.grid)) }
            Choice(stringResource(R.string.assets_bounding_box), options.boundingBox) { onOptions(options.copy(boundingBox = !options.boundingBox)) }
        }
    }
}

@Composable
private fun ScenePanel(options: ModelViewOptions, onOptions: (ModelViewOptions) -> Unit, onLook: (CameraPreset) -> Unit, modifier: Modifier) {
    Column(modifier) {
        Title(R.string.assets_section_camera)
        Choices {
            CameraPreset.entries.forEach { preset -> Choice(stringResource(preset.label), selected = false) { onLook(preset) } }
        }
        Choices {
            Choice(stringResource(R.string.assets_orthographic), options.orthographic) { onOptions(options.copy(orthographic = !options.orthographic)) }
            Choice(stringResource(R.string.assets_auto_rotate), options.autoRotate) { onOptions(options.copy(autoRotate = !options.autoRotate)) }
            Choice(stringResource(R.string.assets_z_up), options.zUp) { onOptions(options.copy(zUp = !options.zUp)) }
        }
        Title(R.string.assets_section_light)
        Setting(R.string.assets_light_direction, options.lightAngle, -180f..180f) { onOptions(options.copy(lightAngle = it)) }
        Setting(R.string.assets_exposure, options.exposure, -2f..2f) { onOptions(options.copy(exposure = it)) }
        Choices {
            Backdrop.entries.forEach { backdrop -> Choice(stringResource(backdrop.label), options.backdrop == backdrop) { onOptions(options.copy(backdrop = backdrop)) } }
        }
    }
}

@Composable
private fun PartsPanel(mesh: Mesh, options: ModelViewOptions, onOptions: (ModelViewOptions) -> Unit, modifier: Modifier) {
    fun hide(parts: Set<Int>) = onOptions(options.copy(hiddenParts = parts))
    Column(modifier) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                pluralStringResource(R.plurals.assets_part_count, mesh.parts.size, mesh.parts.size),
                style = MaterialTheme.typography.labelMedium,
                modifier = Modifier.weight(1f),
            )
            TextButton(onClick = { hide(emptySet()) }, enabled = options.hiddenParts.isNotEmpty()) { Text(stringResource(R.string.assets_show_all)) }
        }
        LazyColumn {
            itemsIndexed(mesh.parts) { index, part ->
                val shown = index !in options.hiddenParts
                fun toggle() = hide(if (shown) options.hiddenParts + index else options.hiddenParts - index)
                Row(Modifier.fillMaxWidth().clickable { toggle() }, verticalAlignment = Alignment.CenterVertically) {
                    Checkbox(checked = shown, onCheckedChange = { toggle() })
                    Column(Modifier.weight(1f)) {
                        val material = mesh.materials[part.material].name
                        Text(
                            part.name.ifBlank { material }.ifBlank { stringResource(R.string.assets_part_number, index + 1) },
                            style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis,
                        )
                        val triangles = pluralStringResource(R.plurals.assets_triangle_count, part.triangleCount, part.triangleCount)
                        Hint(if (material.isBlank()) triangles else "$material · $triangles")
                    }
                    TextButton(onClick = { hide(mesh.parts.indices.toSet() - index) }) { Text(stringResource(R.string.assets_show_only)) }
                }
            }
        }
    }
}

@Composable
private fun InfoPanel(mesh: Mesh, report: MeshReport?, textures: Map<Int, TextureStatus>, modifier: Modifier) {
    Column(modifier) {
        Title(R.string.assets_section_geometry)
        Fact(R.string.assets_info_size, report?.let { "${number(it.width)} × ${number(it.height)} × ${number(it.depth)}" })
        Fact(R.string.assets_info_vertices, "%,d".format(mesh.vertexCount))
        Fact(R.string.assets_info_triangles, "%,d".format(mesh.triangleCount))
        Fact(R.string.assets_info_area, report?.let { number(it.surfaceArea) })
        report?.volume?.let { Fact(R.string.assets_info_volume, number(it)) }
        Fact(
            R.string.assets_info_surface,
            report?.let { r ->
                when (val open = r.openEdges) {
                    null -> stringResource(R.string.assets_info_not_checked)
                    0 -> stringResource(R.string.assets_info_closed)
                    else -> pluralStringResource(R.plurals.assets_open_edges, open, open)
                }
            },
        )
        if (report != null && report.degenerateTriangles > 0) Fact(R.string.assets_info_degenerate, "%,d".format(report.degenerateTriangles), warning = true)
        Fact(R.string.assets_info_uv, stringResource(if (mesh.texCoords != null) R.string.assets_yes else R.string.assets_no))
        Fact(R.string.assets_info_colors, stringResource(if (mesh.colors != null) R.string.assets_yes else R.string.assets_no))
        Fact(R.string.assets_info_grid, remember(report) { report?.let { number(MeshInspector.gridStep(maxOf(it.width, it.height, it.depth))) } })

        if (mesh.textures.isNotEmpty() || mesh.missingTextures.isNotEmpty()) Title(R.string.assets_section_textures)
        mesh.textures.forEachIndexed { index, source ->
            val status = textures[index]
            Fact(
                source.name,
                when {
                    status == null -> stringResource(R.string.assets_loading)
                    status.failed -> stringResource(R.string.assets_texture_failed)
                    else -> "${status.width} × ${status.height}"
                },
                warning = status?.failed == true,
            )
        }
        mesh.missingTextures.forEach { Fact(it, stringResource(R.string.assets_texture_missing), warning = true) }
    }
}

@Composable
private fun Title(@StringRes text: Int) {
    Text(stringResource(text), style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary, modifier = Modifier.padding(top = 8.dp))
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun Choices(content: @Composable () -> Unit) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) { content() }
}

@Composable
private fun Choice(text: String, selected: Boolean, enabled: Boolean = true, onClick: () -> Unit) {
    FilterChip(selected = selected, onClick = onClick, enabled = enabled, label = { Text(text) })
}

@Composable
private fun Setting(@StringRes label: Int, value: Float, range: ClosedFloatingPointRange<Float>, onChange: (Float) -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(stringResource(label), style = MaterialTheme.typography.bodySmall, modifier = Modifier.width(96.dp))
        Slider(value = value, onValueChange = onChange, valueRange = range, modifier = Modifier.weight(1f))
    }
}

@Composable
private fun Fact(@StringRes label: Int, value: String?, warning: Boolean = false) = Fact(stringResource(label), value ?: "…", warning)

@Composable
private fun Fact(label: String, value: String, warning: Boolean = false) {
    Row(Modifier.fillMaxWidth().padding(vertical = 2.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        Text(label, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.MiddleEllipsis, modifier = Modifier.weight(1f))
        Text(value, style = MaterialTheme.typography.bodySmall, color = if (warning) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface)
    }
}

@Composable
private fun Hint(text: String, modifier: Modifier = Modifier) {
    Text(text, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 2, modifier = modifier)
}

@get:StringRes
private val CameraPreset.label: Int
    get() = when (this) {
        CameraPreset.FRONT -> R.string.assets_look_front
        CameraPreset.BACK -> R.string.assets_look_back
        CameraPreset.LEFT -> R.string.assets_look_left
        CameraPreset.RIGHT -> R.string.assets_look_right
        CameraPreset.TOP -> R.string.assets_look_top
        CameraPreset.BOTTOM -> R.string.assets_look_bottom
    }

/** Four significant digits, for models measured in anything from microns to kilometers. */
private fun number(value: Number): String = "%.4g".format(value.toDouble())

private val PANEL_HEIGHT = 260.dp
