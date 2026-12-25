package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.SwitchRow

/**
 * The open project's tab width: the one from Settings ([settingsWidth]) or its own.
 *
 * @param current the project's own width, or null while it follows Settings.
 * @param onApply gets the choice (null follows Settings) and whether to convert the existing code.
 */
@Composable
internal fun TabWidthDialog(
    projectName: String,
    current: Int?,
    settingsWidth: Int,
    readOnly: Boolean,
    onApply: (width: Int?, convert: Boolean) -> Unit,
    onDismiss: () -> Unit,
) {
    var chosen by rememberSaveable { mutableStateOf(current) }
    var convert by rememberSaveable { mutableStateOf(true) }
    // A width typed into nativeforge.json stays on the list.
    val widths = (AppSettings.TAB_WIDTHS + listOfNotNull(current)).distinct().sorted()
    NfDialog(
        title = stringResource(R.string.settings_tab_width),
        subtitle = projectName,
        onDismiss = onDismiss,
        maxWidth = 420.dp,
        actions = {
            DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
            DialogPrimaryButton(stringResource(R.string.action_apply), { onApply(chosen, convert && !readOnly) })
        },
    ) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(vertical = 6.dp)) {
            WidthRow(
                stringResource(R.string.tab_width_follow),
                stringResource(R.string.settings_tab_width_spaces, settingsWidth),
                selected = chosen == null,
            ) { chosen = null }
            widths.forEach { width ->
                WidthRow(stringResource(R.string.settings_tab_width_spaces, width), selected = chosen == width) { chosen = width }
            }
            if (!readOnly) {
                HorizontalDivider(Modifier.padding(vertical = 6.dp), color = MaterialTheme.colorScheme.outlineVariant)
                SwitchRow(
                    stringResource(R.string.tab_width_convert),
                    convert,
                    { convert = it },
                    modifier = Modifier.padding(horizontal = 14.dp),
                    subtitle = stringResource(R.string.tab_width_convert_summary),
                )
            }
        }
    }
}

@Composable
private fun WidthRow(title: String, subtitle: String? = null, selected: Boolean, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .selectable(selected = selected, onClick = onClick, role = Role.RadioButton)
            .heightIn(min = 44.dp)
            .padding(horizontal = 14.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(selected = selected, onClick = null)
        Column(Modifier.padding(start = 10.dp)) {
            Text(title, style = MaterialTheme.typography.bodyMedium)
            subtitle?.let { Text(it, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant) }
        }
    }
}
