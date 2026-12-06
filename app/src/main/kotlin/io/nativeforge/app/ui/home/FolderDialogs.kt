package io.nativeforge.app.ui.home

import io.nativeforge.app.R
import androidx.compose.ui.res.stringResource
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import io.nativeforge.core.project.ProjectNameValidator
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog

/** What a folder chosen in the system picker is used for. */
enum class FolderPurpose { OPEN_PROJECT, NEW_PROJECT_LOCATION }

/**
 * Asked before the first folder pick: building in place needs Android's "Files and media"
 * permission. Opening a project can fall back to importing a copy without it.
 */
@Composable
fun StorageAccessDialog(purpose: FolderPurpose, onAllow: () -> Unit, onCopyInstead: () -> Unit, onDismiss: () -> Unit) {
    NfDialog(
        title = if (purpose == FolderPurpose.OPEN_PROJECT) stringResource(R.string.folder_access_title_open) else stringResource(R.string.folder_access_title_create),
        onDismiss = onDismiss,
        maxWidth = 480.dp,
        actions = {
            DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
            if (purpose == FolderPurpose.OPEN_PROJECT) DialogSecondaryButton(stringResource(R.string.folder_import_copy), onCopyInstead)
            DialogPrimaryButton(stringResource(R.string.folder_allow_access), onAllow)
        },
    ) {
        Text(
            if (purpose == FolderPurpose.OPEN_PROJECT) stringResource(R.string.folder_access_message_open)
            else stringResource(R.string.folder_access_message_create),
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(14.dp),
        )
    }
}

/**
 * A picked folder that cannot be built in place: it belongs to another app (a cloud drive)
 * or NativeForge has no file access. Offers to copy it into the workspace.
 */
@Composable
fun ImportCopyDialog(
    folderName: String,
    onPhoneStorage: Boolean,
    onImport: () -> Unit,
    onOpenSettings: () -> Unit,
    onDismiss: () -> Unit,
) {
    NfDialog(
        title = stringResource(R.string.folder_import_title, folderName),
        onDismiss = onDismiss,
        maxWidth = 480.dp,
        actions = {
            DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
            if (onPhoneStorage) DialogSecondaryButton(stringResource(R.string.folder_allow_access), onOpenSettings)
            DialogPrimaryButton(stringResource(R.string.folder_import_copy), onImport)
        },
    ) {
        Text(
            if (onPhoneStorage) {
                stringResource(R.string.folder_import_no_permission)
            } else {
                stringResource(R.string.folder_import_not_on_phone)
            },
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(14.dp),
        )
    }
}

/** A valid, unused project name for a copied folder called [folderName]. */
internal fun projectNameForCopy(folderName: String, existingNames: Set<String>): String {
    val cleaned = folderName.replace(Regex("[^A-Za-z0-9 _.-]"), "_").trim(' ', '.', '-', '_').take(56)
        .ifEmpty { "Imported" }
        .let { if (it.first().isLetterOrDigit()) it else "Project $it" }
    return generateSequence(1) { it + 1 }
        .map { if (it == 1) cleaned else "$cleaned $it" }
        .first { it !in existingNames && ProjectNameValidator.validate(it) == null }
}
