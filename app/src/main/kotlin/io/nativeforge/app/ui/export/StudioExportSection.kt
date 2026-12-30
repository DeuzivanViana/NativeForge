package io.nativeforge.app.ui.export

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.app.ui.progress.TaskStatusView
import io.nativeforge.core.ui.component.FormSection
import java.io.File

/** What the exported project holds, shown when "Android Studio project" is the export target. */
@Composable
internal fun StudioTargetInfo() {
    FormSection(stringResource(R.string.export_section_studio)) {
        listOf(R.string.export_studio_description, R.string.export_studio_signing).forEach { text ->
            Text(stringResource(text), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

/** Progress, errors and the finished project's actions, in the export screen's bottom panel. */
@Composable
internal fun StudioResult(state: ExportUiState, onSave: (File) -> Unit) {
    val context = LocalContext.current
    when (val status = state.studioStatus) {
        is ExportStatus.Working -> TaskStatusView(status.task)
        is ExportStatus.Failed -> ExportError(status.message)
        is ExportStatus.Done -> {
            ResultSummary(stringResource(R.string.export_studio_ready), status.apk, status.seconds)
            val export = state.studioExport
            if (!export?.missingPackages.isNullOrEmpty()) {
                AdviceRow(stringResource(R.string.export_studio_missing_packages, export.missingPackages.joinToString()))
            }
            if (!export?.prebuiltLibraries.isNullOrEmpty()) {
                AdviceRow(stringResource(R.string.export_studio_prebuilt, export.prebuiltLibraries.joinToString()))
            }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                WebButton(stringResource(R.string.export_web_save_zip), filled = true) { onSave(status.apk) }
                WebButton(stringResource(R.string.export_share)) { shareZip(context, status.apk) }
            }
        }
        ExportStatus.Idle -> Unit
    }
}
