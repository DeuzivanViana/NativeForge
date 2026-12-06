package io.nativeforge.app.ui.workspace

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
        title = "Build a project from outside?",
        subtitle = project.name,
        onDismiss = onDismiss,
        maxWidth = 480.dp,
        actions = {
            DialogSecondaryButton("Cancel", onDismiss)
            DialogPrimaryButton("I trust it, build", onTrust)
        },
    ) {
        Column(Modifier.verticalScroll(rememberScrollState()).padding(14.dp)) {
            Text(
                "This project was cloned, copied or opened from a folder. Building and running it executes its code " +
                    "with NativeForge's permissions: it can read and change your other projects and the app's private files. " +
                    "Continue only if you trust where it came from, or read its build files first.",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Text(
                "What the build runs:",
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
