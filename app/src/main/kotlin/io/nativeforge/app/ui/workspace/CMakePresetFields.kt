package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.height
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.project.CMakePreset
import io.nativeforge.core.project.CMakePresets
import io.nativeforge.core.ui.component.FieldLabel
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File

/**
 * Picks the configure presets of the project in [root] for debug and release builds. Shows
 * nothing for projects without a presets file, which build from CMakeLists.txt alone.
 */
@Composable
internal fun CMakePresetFields(
    root: File,
    preset: String,
    onPreset: (String) -> Unit,
    releasePreset: String,
    onReleasePreset: (String) -> Unit,
) {
    val presets by produceState<CMakePresets?>(initialValue = null, root) {
        value = withContext(Dispatchers.IO) { CMakePresets.read(root) }
    }
    val available = presets?.configurePresets ?: if (preset.isEmpty()) return else emptyList()
    FieldLabel(stringResource(R.string.build_settings_cmake_preset))
    PresetChips(available, preset, stringResource(R.string.build_settings_cmake_preset_none), onPreset)
    val description = available.firstOrNull { it.name == preset }?.description.orEmpty()
    SettingsHint(
        when {
            available.isEmpty() && presets != null -> stringResource(R.string.build_settings_cmake_preset_unavailable)
            preset.isEmpty() -> stringResource(R.string.build_settings_cmake_preset_none_hint)
            else -> description.ifEmpty { stringResource(R.string.build_settings_cmake_preset_hint) }
        },
    )
    if (preset.isNotEmpty()) {
        FieldLabel(stringResource(R.string.build_settings_cmake_release_preset))
        PresetChips(available, releasePreset, stringResource(R.string.build_settings_cmake_release_preset_same), onReleasePreset)
        SettingsHint(stringResource(R.string.build_settings_cmake_release_preset_hint))
    }
}

/** One chip per preset, after one for "" labelled [emptyLabel]. A chosen preset that is gone stays visible. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun PresetChips(presets: List<CMakePreset>, selected: String, emptyLabel: String, onSelect: (String) -> Unit) {
    val names = (listOf("") + presets.map { it.name } + selected).distinct()
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        names.forEach { name ->
            FilterChip(
                selected = name == selected,
                onClick = { onSelect(name) },
                label = { Text(name.ifEmpty { emptyLabel }, style = MaterialTheme.typography.labelMedium) },
                modifier = Modifier.height(28.dp),
            )
        }
    }
}
