package io.nativeforge.app.ui.settings

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import io.nativeforge.app.R
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.di.tabWidthViewModel
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.app.ui.progress.TaskStatusView
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.SegmentedChoice

/** The tab width, and the way to give it to the projects that already exist. */
@Composable
internal fun TabWidthSetting(width: Int) {
    val container = appContainer()
    val viewModel: TabWidthViewModel = viewModel(factory = viewModelFactory { initializer { container.tabWidthViewModel() } })
    val state by viewModel.state.collectAsStateWithLifecycle()

    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(stringResource(R.string.settings_tab_width), style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
        SegmentedChoice(
            options = AppSettings.TAB_WIDTHS,
            selected = width,
            onSelect = viewModel::select,
            label = { stringResource(R.string.settings_tab_width_spaces, it) },
            modifier = Modifier.width(240.dp),
        )
    }
    TextButton(onClick = viewModel::ask) { Text(stringResource(R.string.settings_tab_width_apply)) }
    TabWidthDialog(state, onApply = viewModel::applyToProjects, onDismiss = viewModel::dismiss)
}

@Composable
private fun TabWidthDialog(state: TabWidthApply, onApply: () -> Unit, onDismiss: () -> Unit) {
    if (state == TabWidthApply.Idle) return
    NfDialog(
        title = stringResource(if (state is TabWidthApply.Asking) R.string.settings_tab_width_apply_title else R.string.settings_tab_width),
        onDismiss = onDismiss,
        maxWidth = 420.dp,
        actions = {
            when (state) {
                is TabWidthApply.Asking -> {
                    DialogSecondaryButton(stringResource(R.string.action_not_now), onDismiss)
                    DialogPrimaryButton(stringResource(R.string.settings_tab_width_apply_confirm), onApply)
                }
                is TabWidthApply.Working -> DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
                else -> DialogPrimaryButton(stringResource(R.string.action_close), onDismiss)
            }
        },
    ) {
        Box(Modifier.padding(14.dp)) {
            when (state) {
                is TabWidthApply.Asking -> DialogText(stringResource(R.string.settings_tab_width_apply_text, state.width))
                is TabWidthApply.Working -> TaskStatusView(state.task)
                is TabWidthApply.Done -> DialogText(state.summary)
                TabWidthApply.Idle -> Unit
            }
        }
    }
}

@Composable
private fun DialogText(text: String) {
    Text(text, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
}
