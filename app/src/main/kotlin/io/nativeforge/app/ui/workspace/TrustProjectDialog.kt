package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import androidx.compose.ui.res.stringResource
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog

/**
 * Asked before the first build of a project that came from outside the IDE (a cloned
 * repository, a copied or opened folder): its build scripts and flags run with the app's
 * permissions, so the user confirms they trust where it came from.
 */
@Composable
fun TrustProjectDialog(project: Project, onTrust: () -> Unit, onDismiss: () -> Unit) {
    val risks = remember(project) { ProjectTrust.risks(project) }
    NfDialog(
        title = stringResource(R.string.trust_title),
        subtitle = project.name,
        onDismiss = onDismiss,
        maxWidth = 480.dp,
        actions = {
            DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
            DialogPrimaryButton(stringResource(R.string.trust_confirm), onTrust)
        },
    ) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(14.dp)) {
            Text(
                stringResource(R.string.trust_message),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Text(
                stringResource(R.string.trust_build_runs),
                style = MaterialTheme.typography.labelLarge,
                modifier = Modifier.padding(top = 10.dp, bottom = 4.dp),
            )
            risks.forEach { line ->
                Text(
                    "• $line",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(vertical = 2.dp),
                )
            }
        }
    }
}
