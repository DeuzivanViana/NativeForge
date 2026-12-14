package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.system.CMakeProgram
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog
import java.io.File

/**
 * Picks the CMake target whose program runs ([io.nativeforge.core.project.model.ProjectConfig.runTarget])
 * among the programs CMake reported at the last configure, and runs the tests.
 *
 * @param programs null before the project was configured once ([loading] while they are read).
 * @param current the saved run target, "" for automatic.
 * @param buildDir the CMake build folder, to show each program's path inside it.
 */
@Composable
fun RunTargetDialog(
    projectName: String,
    programs: List<CMakeProgram>?,
    loading: Boolean,
    current: String,
    buildDir: File,
    onPick: (String) -> Unit,
    onRunTests: () -> Unit,
    onDismiss: () -> Unit,
) {
    val sharedLibraryLabel = stringResource(R.string.run_target_shared_library)
    val testLabel = stringResource(R.string.run_target_test)
    NfDialog(
        title = stringResource(R.string.run_target_title),
        subtitle = projectName,
        onDismiss = onDismiss,
        actions = {
            DialogSecondaryButton(stringResource(R.string.run_target_run_tests), { onDismiss(); onRunTests() })
            DialogPrimaryButton(stringResource(R.string.action_close), onDismiss)
        },
    ) {
        Column(
            Modifier.verticalScroll(rememberScrollState()).padding(vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            ProgramRow(
                title = stringResource(R.string.run_target_automatic),
                subtitle = stringResource(R.string.run_target_automatic_hint),
                selected = current.isEmpty(),
                monospace = false,
                onClick = { onPick(""); onDismiss() },
            )
            when {
                loading -> Hint(stringResource(R.string.run_target_loading))
                programs == null -> Hint(stringResource(R.string.run_target_not_configured))
                programs.isEmpty() -> Hint(stringResource(R.string.run_target_none))
                else -> programs.forEach { program ->
                    val path = program.file.relativeToOrNull(buildDir)?.path ?: program.file.path
                    val details = buildList {
                        add(path)
                        if (program.kind == ArtifactKind.SHARED_LIBRARY) add(sharedLibraryLabel)
                        if (program.isTest) add(testLabel)
                    }
                    ProgramRow(
                        title = program.name,
                        subtitle = details.joinToString(" · "),
                        selected = current == program.name,
                        monospace = true,
                        onClick = { onPick(program.name); onDismiss() },
                    )
                }
            }
            if (current.isNotEmpty() && programs != null && programs.none { it.name == current }) {
                Hint(stringResource(R.string.run_target_missing, current))
            }
        }
    }
}

@Composable
private fun ProgramRow(title: String, subtitle: String, selected: Boolean, monospace: Boolean, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .selectable(selected = selected, onClick = onClick, role = Role.RadioButton)
            .padding(horizontal = 8.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(selected = selected, onClick = null)
        Column(Modifier.padding(start = 8.dp)) {
            Text(
                title,
                style = MaterialTheme.typography.bodyMedium,
                fontFamily = if (monospace) FontFamily.Monospace else null,
                color = if (selected) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
            )
            Text(subtitle, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

@Composable
private fun Hint(text: String) {
    Text(
        text,
        style = MaterialTheme.typography.labelSmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
        modifier = Modifier.padding(horizontal = 16.dp, vertical = 8.dp),
    )
}
