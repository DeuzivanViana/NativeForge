package io.nativeforge.app.ui.export

import androidx.annotation.StringRes
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Android
import androidx.compose.material.icons.filled.ArrowDropDown
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.export.TargetSdkAdvice
import io.nativeforge.core.project.model.TargetSdk
import io.nativeforge.core.ui.component.DenseRow
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.theme.LocalAppPalette

/** The Android API the exported app targets, with what that choice means for it below. */
@Composable
internal fun TargetSdkField(selected: Int, advice: List<TargetSdkAdvice>, onSelect: (Int) -> Unit) {
    var menu by remember { mutableStateOf(false) }
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        FieldLabel(stringResource(R.string.export_target_api))
        Box {
            DenseRow(
                title = targetSdkName(selected),
                subtitle = stringResource(R.string.export_target_api_hint),
                icon = Icons.Filled.Android,
                onClick = { menu = true },
            ) {
                Icon(Icons.Filled.ArrowDropDown, contentDescription = null, tint = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                TargetSdk.ALL.forEach { api ->
                    DropdownMenuItem(text = { Text(targetSdkName(api)) }, onClick = { menu = false; onSelect(api) })
                }
            }
        }
        advice.forEach { AdviceRow(stringResource(it.text)) }
    }
}

@Composable
internal fun AdviceRow(text: String) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Icon(
            Icons.Filled.Warning,
            contentDescription = null,
            tint = LocalAppPalette.current.warning,
            modifier = Modifier.padding(top = 1.dp).size(14.dp),
        )
        Text(text, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurface)
    }
}

@Composable
private fun targetSdkName(api: Int): String {
    val name = stringResource(R.string.export_target_api_name, TargetSdk.androidVersion(api), api)
    return if (api == TargetSdk.DEFAULT) stringResource(R.string.export_target_api_recommended, name) else name
}

@get:StringRes
private val TargetSdkAdvice.text: Int
    get() = when (this) {
        TargetSdkAdvice.PLAY_REJECTS_BUNDLE -> R.string.export_api_play_rejects_bundle
        TargetSdkAdvice.NOT_FOR_PLAY -> R.string.export_api_not_for_play
        TargetSdkAdvice.OLD_APP_WARNING -> R.string.export_api_old_app
        TargetSdkAdvice.STORAGE_LIMITED -> R.string.export_api_storage_limited
        TargetSdkAdvice.DRAWS_BEHIND_BARS -> R.string.export_api_behind_bars
        TargetSdkAdvice.BODY_SENSORS_REPLACED -> R.string.export_api_body_sensors
    }
