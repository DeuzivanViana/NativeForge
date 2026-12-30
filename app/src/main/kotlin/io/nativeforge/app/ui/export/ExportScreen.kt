package io.nativeforge.app.ui.export

import io.nativeforge.app.R
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import android.content.Context
import android.content.Intent
import android.graphics.BitmapFactory
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Key
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PhoneAndroid
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.filled.Android
import androidx.compose.material.icons.filled.Computer
import androidx.compose.material.icons.filled.FolderZip
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.Language
import androidx.compose.material.icons.filled.Public
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.text.font.FontFamily
import io.nativeforge.core.common.io.readAtMost
import io.nativeforge.core.ui.theme.LocalAppPalette
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import io.nativeforge.app.signing.SavedKeystore
import io.nativeforge.core.ui.component.WindowWidths
import io.nativeforge.core.ui.component.readableWidth
import io.nativeforge.core.ui.component.DenseRow
import io.nativeforge.core.ui.component.NfConfirmDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import io.nativeforge.app.ui.progress.TaskStatusView
import io.nativeforge.core.ui.component.ProgressBar
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.core.content.FileProvider
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.di.exportViewModel
import io.nativeforge.core.export.ExportValidator
import io.nativeforge.core.export.license.LicenseNotices
import io.nativeforge.core.export.TargetSdkAdvice
import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.ui.component.BottomActionBar
import io.nativeforge.core.ui.component.ChoiceCard
import io.nativeforge.core.ui.component.CompactButtonPadding
import io.nativeforge.core.ui.component.PrimaryActionButton
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.FormSection
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.SegmentedChoice
import io.nativeforge.core.ui.component.SwitchRow
import io.nativeforge.core.ui.component.ToolbarIconButton
import java.io.File

@Composable
fun ExportScreen(projectName: String, onBack: () -> Unit) {
    val container = appContainer()
    val viewModel: ExportViewModel = viewModel(
        key = "export-$projectName",
        factory = viewModelFactory { initializer { container.exportViewModel(projectName) } },
    )
    val state by viewModel.state.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val pickIcon = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        if (uri != null) viewModel.importIcon { context.contentResolver.openInputStream(uri) }
    }
    var creatingKey by remember { mutableStateOf(false) }
    var backupTarget by remember { mutableStateOf<SavedKeystore?>(null) }
    var deleteTarget by remember { mutableStateOf<SavedKeystore?>(null) }
    var saveSource by remember { mutableStateOf<File?>(null) }
    var previewingWeb by remember { mutableStateOf(false) }
    val pickKeystore = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            val bytes = runCatching {
                context.contentResolver.openInputStream(uri)?.use { input ->
                    // Keystores are a few kilobytes; refuse anything that is obviously something else.
                    input.readAtMost(MAX_KEYSTORE_BYTES + 1)
                }
            }.getOrNull()
            val name = uri.lastPathSegment?.substringAfterLast('/') ?: "keystore"
            when {
                bytes == null -> Unit
                bytes.size > MAX_KEYSTORE_BYTES -> viewModel.startImport(ByteArray(0), name)
                else -> viewModel.startImport(bytes, name)
            }
        }
    }
    val backUpKey = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        val target = backupTarget
        if (uri != null && target != null) viewModel.backUpKey(target.id) { context.contentResolver.openOutputStream(uri) }
        backupTarget = null
    }
    val saveCopy = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        val source = saveSource
        if (uri != null && source != null) viewModel.saveCopy(source) { context.contentResolver.openOutputStream(uri) }
        saveSource = null
    }

    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)) {
        CompactTopBar(
            title = stringResource(R.string.export_title),
            subtitle = java.io.File(projectName).name,
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
        )
        val settings = state.settings
        if (settings == null) {
            // Reading the project, usually too quick to see.
            ProgressBar(null, Modifier.fillMaxWidth())
            return@Column
        }
        val graphical = state.project?.config?.runtime != RuntimeKind.CONSOLE
        var target by rememberSaveable { mutableStateOf(ExportTarget.ANDROID) }
        // A tablet on its side shows the Android settings in two columns; otherwise one column,
        // centred and at most 720dp wide.
        BoxWithConstraints(Modifier.fillMaxWidth().weight(1f)) {
            val twoColumns = maxWidth >= WindowWidths.Expanded && target != ExportTarget.WEB
            Column(
                Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState())
                    .padding(12.dp)
                    .readableWidth(if (twoColumns) TwoColumnWidth else WindowWidths.Readable),
                verticalArrangement = Arrangement.spacedBy(16.dp),
            ) {
                TargetPicker(target, onSelect = { target = it }, webAvailable = !graphical)
                when (target) {
                    ExportTarget.ANDROID, ExportTarget.STUDIO -> {
                        val studio = target == ExportTarget.STUDIO
                        if (studio) StudioTargetInfo()
                        // What the app is and how it is built, then what it may do and how it is signed.
                        val appAndBuild: @Composable () -> Unit = {
                            AppSection(settings, viewModel)
                            IconSection(settings, state, viewModel, onPick = { pickIcon.launch("image/*") })
                            DisplaySection(settings, graphical, viewModel)
                            // Gradle builds both a debug and a release app.
                            BuildSection(settings, state, viewModel, chooseOptimization = !studio)
                        }
                        val packageAndSigning: @Composable () -> Unit = {
                            PermissionsSection(
                                permissions = settings.permissions,
                                onChange = { value -> viewModel.update { it.copy(permissions = value) } },
                            )
                            PackageSection(settings, state, viewModel, chooseFormat = !studio)
                            LicensesSection(state.copyleftPackages)
                            if (!studio) FormSection(stringResource(R.string.export_section_signing)) {
                                Column {
                                    DenseRow(
                                        title = stringResource(R.string.export_device_key),
                                        subtitle = stringResource(R.string.export_device_key_summary),
                                        icon = Icons.Filled.PhoneAndroid,
                                        selected = settings.signingKeyId == null,
                                        onClick = { viewModel.selectKey(null) },
                                    )
                                    state.keystores.forEach { key ->
                                        KeyRow(
                                            key = key,
                                            selected = key.id == settings.signingKeyId,
                                            onSelect = { viewModel.selectKey(key.id) },
                                            onBackUp = { backupTarget = key; backUpKey.launch(viewModel.keyFileName(key)) },
                                            onForgetPassword = { viewModel.forgetPasswords(key.id) },
                                            onDelete = { deleteTarget = key },
                                        )
                                    }
                                }
                                val selectedKey = state.keystores.firstOrNull { it.id == settings.signingKeyId }
                                if (settings.signingKeyId != null && selectedKey == null) {
                                    Text(stringResource(R.string.export_key_deleted), color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.labelSmall)
                                }
                                if (selectedKey != null && !selectedKey.backedUp) {
                                    Text(
                                        stringResource(R.string.export_key_backup_warning),
                                        color = MaterialTheme.colorScheme.error,
                                        style = MaterialTheme.typography.labelSmall,
                                    )
                                }
                                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                    CompactButton(stringResource(R.string.export_new_key)) { creatingKey = true }
                                    CompactButton(stringResource(R.string.export_import_keystore), outlined = true) { pickKeystore.launch(arrayOf("*/*")) }
                                }
                                state.keyMessage?.let { message ->
                                    Text(message, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.primary)
                                }
                            }
                            state.problems.forEach { Text(it, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall) }
                        }
                        if (twoColumns) {
                            Row(horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(16.dp)) { appAndBuild() }
                                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(16.dp)) { packageAndSigning() }
                            }
                        } else {
                            appAndBuild()
                            packageAndSigning()
                        }
                    }
                    ExportTarget.WEB -> {
                        WebTargetInfo(consoleProgram = !graphical)
                        FormSection(stringResource(R.string.export_section_page)) {
                            NfTextField(
                                value = settings.appName,
                                onValueChange = { value -> viewModel.update { it.copy(appName = value) } },
                                label = stringResource(R.string.export_page_title),
                                supportingText = stringResource(R.string.export_page_title_hint),
                            )
                        }
                        BuildSection(settings, state, viewModel)
                    }
                }
            }
        }
        // The result and the main action stay on screen while the settings scroll.
        BottomActionBar {
            val result: @Composable () -> Unit = {
                when (target) {
                    ExportTarget.ANDROID -> AndroidResult(
                        status = state.status,
                        onInstall = { installApk(context, it) },
                        onSave = { file -> saveSource = file; saveCopy.launch(file.name) },
                        onShare = { shareApk(context, it) },
                    )
                    ExportTarget.STUDIO -> StudioResult(state, onSave = { zip -> saveSource = zip; saveCopy.launch(zip.name) })
                    ExportTarget.WEB -> WebResult(
                        state = state,
                        onPreview = { previewingWeb = true },
                        onSave = { zip -> saveSource = zip; saveCopy.launch(zip.name) },
                    )
                }
                state.saving?.let { TaskStatusView(it) }
                state.saveMessage?.let {
                    Text(it, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.primary)
                }
            }
            val action: @Composable (Modifier) -> Unit = { modifier ->
                val (status, cancel) = when (target) {
                    ExportTarget.ANDROID -> state.status to viewModel::cancelExport
                    ExportTarget.STUDIO -> state.studioStatus to viewModel::cancelStudioExport
                    ExportTarget.WEB -> state.webStatus to viewModel::cancelWebExport
                }
                // The button turns into Cancel under the finger, the first sign that the tap counted.
                if (status is ExportStatus.Working) CancelButton(cancel, modifier)
                else when (target) {
                    ExportTarget.ANDROID -> PrimaryActionButton(
                        text = if (settings.format == ExportSettings.Format.AAB) stringResource(R.string.export_build_aab) else stringResource(R.string.export_build_apk),
                        icon = Icons.Filled.Android,
                        enabled = true,
                        onClick = viewModel::export,
                        modifier = modifier,
                    )
                    ExportTarget.STUDIO -> PrimaryActionButton(
                        text = stringResource(R.string.export_build_studio),
                        icon = Icons.Filled.FolderZip,
                        enabled = true,
                        onClick = viewModel::exportStudio,
                        modifier = modifier,
                    )
                    ExportTarget.WEB -> PrimaryActionButton(
                        text = stringResource(R.string.export_build_web),
                        icon = Icons.Filled.Public,
                        enabled = !graphical,
                        onClick = { viewModel.exportWeb() },
                        modifier = modifier,
                    )
                }
            }
            BoxWithConstraints {
                if (maxWidth >= WindowWidths.Expanded) {
                    // Wide screens: the result and the button side by side instead of a 1200dp button.
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(10.dp)) { result() }
                        action(Modifier.width(320.dp))
                    }
                } else {
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        result()
                        action(Modifier)
                    }
                }
            }
        }
    }

    state.webDownloadPrompt?.let { prompt ->
        WebDownloadDialog(prompt, onAccept = { viewModel.exportWeb(downloadAccepted = true) }, onDecline = viewModel::dismissWebDownload)
    }
    val webPage = state.webPage
    if (previewingWeb && webPage != null) {
        WebPreviewDialog(webPage, state.settings?.appName.orEmpty(), onDismiss = { previewingWeb = false })
    }

    if (creatingKey) CreateKeyDialog(viewModel, state.settings?.appName.orEmpty().ifBlank { java.io.File(projectName).name }) { creatingKey = false }
    state.pendingImport?.let { pending -> ImportKeyDialog(viewModel, pending, onDismiss = viewModel::cancelImport) }
    state.passwordPrompt?.let { key ->
        KeyPasswordDialog(
            keystore = key,
            error = (state.status as? ExportStatus.Failed)?.message,
            onExport = { passwords, remember -> viewModel.export(passwords, remember) },
            onDismiss = viewModel::dismissPasswordPrompt,
        )
    }
    deleteTarget?.let { key ->
        NfConfirmDialog(
            title = stringResource(R.string.export_delete_key_title, key.name),
            message = stringResource(R.string.export_delete_key_message),
            confirmLabel = stringResource(R.string.action_delete),
            destructive = true,
            onConfirm = { viewModel.deleteKey(key.id); deleteTarget = null },
            onDismiss = { deleteTarget = null },
        )
    }
}

/** Widest the export form gets in two columns, on a tablet on its side. */
private val TwoColumnWidth = 1200.dp

/** Where the program goes: an Android app (APK/AAB), a project to build that app on a computer, or a web page (WebAssembly). */
internal enum class ExportTarget { ANDROID, STUDIO, WEB }

@Composable
private fun TargetPicker(selected: ExportTarget, onSelect: (ExportTarget) -> Unit, webAvailable: Boolean) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.height(IntrinsicSize.Min)) {
        ChoiceCard(
            icon = Icons.Filled.PhoneAndroid,
            title = stringResource(R.string.export_target_android),
            subtitle = stringResource(R.string.export_target_android_summary),
            selected = selected == ExportTarget.ANDROID,
            onClick = { onSelect(ExportTarget.ANDROID) },
            modifier = Modifier.weight(1f).fillMaxHeight(),
        )
        ChoiceCard(
            icon = Icons.Filled.Computer,
            title = stringResource(R.string.export_target_studio),
            subtitle = stringResource(R.string.export_target_studio_summary),
            selected = selected == ExportTarget.STUDIO,
            onClick = { onSelect(ExportTarget.STUDIO) },
            modifier = Modifier.weight(1f).fillMaxHeight(),
        )
        ChoiceCard(
            icon = Icons.Filled.Language,
            title = stringResource(R.string.export_target_web),
            subtitle = if (webAvailable) stringResource(R.string.export_target_web_summary) else stringResource(R.string.export_target_web_console_only),
            selected = selected == ExportTarget.WEB,
            onClick = { onSelect(ExportTarget.WEB) },
            modifier = Modifier.weight(1f).fillMaxHeight(),
        )
    }
}

@Composable
private fun AndroidResult(status: ExportStatus, onInstall: (File) -> Unit, onSave: (File) -> Unit, onShare: (File) -> Unit) {
    when (status) {
        is ExportStatus.Working -> TaskStatusView(status.task)
        is ExportStatus.Failed -> ExportError(status.message)
        is ExportStatus.Done -> {
            val isBundle = status.apk.extension == ExportSettings.Format.AAB.extension
            ResultSummary(if (isBundle) stringResource(R.string.export_bundle_ready) else stringResource(R.string.export_apk_ready), status.apk, status.seconds)
            if (status.unalignedLibraries.isNotEmpty()) {
                AdviceRow(stringResource(R.string.export_unaligned_libraries, status.unalignedLibraries.joinToString()))
            }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                if (!isBundle) CompactButton(stringResource(R.string.action_install)) { onInstall(status.apk) }
                CompactButton(stringResource(R.string.export_save_to), outlined = !isBundle) { onSave(status.apk) }
                CompactButton(stringResource(R.string.export_share), outlined = true) { onShare(status.apk) }
                status.licenses?.let { CompactButton(stringResource(R.string.export_save_licenses), outlined = true) { onSave(it) } }
            }
        }
        ExportStatus.Idle -> Unit
    }
}

/** Takes the place of the main action, at the same size, while an export runs. */
@Composable
private fun CancelButton(onClick: () -> Unit, modifier: Modifier) {
    OutlinedButton(onClick = onClick, shape = MaterialTheme.shapes.medium, modifier = modifier.fillMaxWidth().height(48.dp)) {
        Text(stringResource(R.string.action_cancel), style = MaterialTheme.typography.titleSmall)
    }
}

/** Every error line, selectable so it can be copied, in a box that scrolls when long. */
@Composable
internal fun ExportError(message: String) {
    Box(Modifier.fillMaxWidth().heightIn(max = 180.dp).verticalScroll(rememberScrollState())) {
        SelectionContainer {
            Text(message, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall, fontFamily = FontFamily.Monospace)
        }
    }
}

@Composable
internal fun ResultSummary(title: String, file: File, seconds: Double) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Icon(Icons.Filled.CheckCircle, contentDescription = null, tint = LocalAppPalette.current.success, modifier = Modifier.size(20.dp))
        Spacer(Modifier.width(8.dp))
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.titleSmall)
            Text(
                stringResource(R.string.export_file_size, file.name, file.length() / 1_048_576.0) + " · " + stringResource(R.string.progress_took, seconds),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

@Composable
private fun AppSection(settings: ExportSettings, viewModel: ExportViewModel) {
    FormSection(stringResource(R.string.export_section_app)) {
        NfTextField(
            value = settings.appName,
            onValueChange = { value -> viewModel.update { it.copy(appName = value) } },
            label = stringResource(R.string.export_app_name),
            error = stringResource(R.string.export_required).takeIf { settings.appName.isBlank() },
        )
        NfTextField(
            value = settings.packageId,
            onValueChange = { value -> viewModel.update { it.copy(packageId = value.trim()) } },
            label = stringResource(R.string.export_package_id),
            monospace = true,
            error = ExportValidator.packageIdProblem(settings.packageId),
            supportingText = stringResource(R.string.export_package_id_hint),
        )
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            NfTextField(
                value = settings.versionName,
                onValueChange = { value -> viewModel.update { it.copy(versionName = value) } },
                label = stringResource(R.string.export_version_name),
                modifier = Modifier.weight(1f),
            )
            NfTextField(
                value = settings.versionCode.toString(),
                onValueChange = { value -> value.toIntOrNull()?.let { code -> viewModel.update { it.copy(versionCode = code) } } },
                label = stringResource(R.string.export_version_code),
                keyboardType = KeyboardType.Number,
                supportingText = stringResource(R.string.export_version_code_hint),
                modifier = Modifier.weight(1f),
            )
        }
    }
}

@Composable
private fun IconSection(settings: ExportSettings, state: ExportUiState, viewModel: ExportViewModel, onPick: () -> Unit) {
    FormSection(stringResource(R.string.export_section_icon)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            IconPreview(state.iconLayer)
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(
                    if (settings.iconPath == null) stringResource(R.string.export_icon_default) else stringResource(R.string.export_icon_custom, settings.iconPath.orEmpty()),
                    style = MaterialTheme.typography.bodyMedium,
                )
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    CompactButton(stringResource(R.string.export_choose_image), onClick = onPick)
                    if (settings.iconPath != null) CompactButton(stringResource(R.string.export_use_default), outlined = true, onClick = viewModel::clearIcon)
                }
            }
        }
        if (settings.iconPath != null) {
            SwitchRow(
                title = stringResource(R.string.export_icon_fill),
                subtitle = stringResource(R.string.export_icon_fill_summary),
                checked = settings.iconFill,
                onCheckedChange = { value -> viewModel.update { it.copy(iconFill = value) } },
            )
        }
    }
}

@Composable
private fun DisplaySection(settings: ExportSettings, graphical: Boolean, viewModel: ExportViewModel) {
    FormSection(stringResource(R.string.new_project_section_display)) {
        Column {
            FieldLabel(stringResource(R.string.export_orientation))
            val rows = ExportSettings.Orientation.entries.let { all ->
                listOf(
                    listOf(all[0], all[5]), // Auto, any rotation
                    listOf(all[1], all[2]), // portrait, landscape
                    listOf(all[3], all[4]), // both-ways variants
                )
            }
            rows.forEach { row ->
                SegmentedChoice(
                    options = row,
                    selected = settings.orientation,
                    onSelect = { value -> viewModel.update { it.copy(orientation = value) } },
                    label = { it.displayName },
                    modifier = Modifier.fillMaxWidth().padding(bottom = 6.dp),
                )
            }
        }
        SwitchRow(
            title = stringResource(R.string.export_full_screen),
            subtitle = stringResource(R.string.export_full_screen_summary),
            checked = settings.immersive,
            enabled = graphical,
            onCheckedChange = { value -> viewModel.update { it.copy(immersive = value) } },
        )
        SwitchRow(
            title = stringResource(R.string.export_keep_screen_on),
            subtitle = stringResource(R.string.export_keep_screen_on_summary),
            checked = settings.keepScreenOn,
            enabled = graphical,
            onCheckedChange = { value -> viewModel.update { it.copy(keepScreenOn = value) } },
        )
        if (!graphical) {
            Text(stringResource(R.string.export_console_terminal_note), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
    }
}

/** Shared by all targets: optimization, arguments and the assets folder. */
@Composable
private fun BuildSection(settings: ExportSettings, state: ExportUiState, viewModel: ExportViewModel, chooseOptimization: Boolean = true) {
    FormSection(stringResource(R.string.export_section_build)) {
        if (chooseOptimization) Column {
            FieldLabel(stringResource(R.string.export_optimization))
            SegmentedChoice(
                options = listOf(true, false),
                selected = settings.releaseBuild,
                onSelect = { value -> viewModel.update { it.copy(releaseBuild = value) } },
                label = { if (it) stringResource(R.string.export_optimization_release) else stringResource(R.string.export_optimization_debug) },
                modifier = Modifier.fillMaxWidth(),
            )
        }
        NfTextField(
            value = state.arguments,
            onValueChange = viewModel::setArguments,
            label = stringResource(R.string.export_program_arguments),
            placeholder = "--level 1",
            monospace = true,
            supportingText = stringResource(R.string.export_program_arguments_hint),
        )
        SwitchRow(
            title = stringResource(R.string.export_include_assets),
            subtitle = if (state.assetCount == 0) {
                stringResource(R.string.export_no_assets)
            } else {
                pluralStringResource(R.plurals.export_asset_count, state.assetCount, state.assetCount)
            },
            checked = settings.bundleAssets,
            onCheckedChange = { value -> viewModel.update { it.copy(bundleAssets = value) } },
        )
    }
}

@Composable
private fun PackageSection(settings: ExportSettings, state: ExportUiState, viewModel: ExportViewModel, chooseFormat: Boolean) {
    FormSection(stringResource(R.string.export_section_package)) {
        if (chooseFormat) {
            SegmentedChoice(
                options = ExportSettings.Format.entries,
                selected = settings.format,
                onSelect = { value -> viewModel.update { it.copy(format = value) } },
                label = { it.displayName },
                modifier = Modifier.fillMaxWidth(),
            )
            Text(
                when (settings.format) {
                    ExportSettings.Format.APK -> stringResource(R.string.export_apk_hint, appAbi(state))
                    ExportSettings.Format.AAB -> stringResource(R.string.export_aab_hint)
                },
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        TargetSdkField(
            selected = settings.targetSdk,
            advice = TargetSdkAdvice.of(settings, state.project?.config?.runtime ?: RuntimeKind.CONSOLE),
            onSelect = { value -> viewModel.update { it.copy(targetSdk = value) } },
        )
    }
}

/** Where the license notices go, and the libraries whose terms reach the whole app. */
@Composable
private fun LicensesSection(copyleftPackages: List<String>) {
    FormSection(stringResource(R.string.export_section_licenses)) {
        Text(
            stringResource(R.string.export_licenses_hint, LicenseNotices.FILE_NAME),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        if (SLINT in copyleftPackages) AdviceRow(stringResource(R.string.export_license_slint))
        val others = copyleftPackages - SLINT
        if (others.isNotEmpty()) AdviceRow(stringResource(R.string.export_license_copyleft, others.joinToString()))
    }
}

/** Slint's package name: it offers a choice of licenses, which the advice explains. */
private const val SLINT = "slint"

@Composable
private fun KeyRow(
    key: SavedKeystore,
    selected: Boolean,
    onSelect: () -> Unit,
    onBackUp: () -> Unit,
    onForgetPassword: () -> Unit,
    onDelete: () -> Unit,
) {
    var menu by remember { mutableStateOf(false) }
    val year = java.util.Calendar.getInstance().apply { timeInMillis = key.validUntil }.get(java.util.Calendar.YEAR)
    DenseRow(
        title = key.name,
        subtitle = stringResource(R.string.export_key_summary, key.alias, key.type.displayName, year, shortFingerprint(key.fingerprint)) +
            if (key.passwordsSaved) " · " + stringResource(R.string.export_password_saved) else "",
        icon = Icons.Filled.Key,
        selected = selected,
        onClick = onSelect,
    ) {
        Box {
            ToolbarIconButton(Icons.Filled.MoreVert, stringResource(R.string.export_key_actions), onClick = { menu = true })
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                DropdownMenuItem(text = { Text(stringResource(R.string.export_back_up)) }, onClick = { menu = false; onBackUp() })
                if (key.passwordsSaved) DropdownMenuItem(text = { Text(stringResource(R.string.export_forget_password)) }, onClick = { menu = false; onForgetPassword() })
                DropdownMenuItem(text = { Text(stringResource(R.string.action_delete)) }, onClick = { menu = false; onDelete() })
            }
        }
    }
}

private fun appAbi(state: ExportUiState): String = state.abi

private const val MAX_KEYSTORE_BYTES = 1 shl 20

@Composable
private fun CompactButton(text: String, outlined: Boolean = false, onClick: () -> Unit) {
    if (outlined) {
        OutlinedButton(onClick = onClick, shape = MaterialTheme.shapes.small, contentPadding = CompactButtonPadding, modifier = Modifier.height(32.dp)) {
            Text(text, style = MaterialTheme.typography.labelLarge, maxLines = 1, softWrap = false)
        }
    } else {
        Button(onClick = onClick, shape = MaterialTheme.shapes.small, contentPadding = CompactButtonPadding, modifier = Modifier.height(32.dp)) {
            Text(text, style = MaterialTheme.typography.labelLarge, maxLines = 1, softWrap = false)
        }
    }
}

/** Approximates the launcher's round mask over the black icon background. */
/**
 * The launcher icon as a round launcher shows it: the black background of the template's
 * adaptive icon with [layer] (the 108 dp foreground the export writes) on top, of which only
 * the central 72 dp are visible. So the preview is the exported icon, default one included.
 */
@Composable
private fun IconPreview(layer: ByteArray?) {
    val bitmap = remember(layer) { layer?.let { BitmapFactory.decodeByteArray(it, 0, it.size) }?.asImageBitmap() }
    val size = 56.dp
    Box(
        Modifier.size(size).clip(CircleShape).background(Color.Black),
        contentAlignment = Alignment.Center,
    ) {
        if (bitmap != null) {
            Image(
                bitmap,
                contentDescription = stringResource(R.string.export_app_icon),
                contentScale = ContentScale.FillBounds,
                modifier = Modifier.requiredSize(size * ADAPTIVE_LAYER_DP / ADAPTIVE_VISIBLE_DP),
            )
        }
    }
}

/** Adaptive icon layers are 108 dp, of which a launcher mask shows at most the central 72 dp. */
private const val ADAPTIVE_LAYER_DP = 108f
private const val ADAPTIVE_VISIBLE_DP = 72f

private fun apkUri(context: Context, apk: File) =
    FileProvider.getUriForFile(context, "${context.packageName}.files", apk)

private fun installApk(context: Context, apk: File) {
    val intent = Intent(Intent.ACTION_VIEW)
        .setDataAndType(apkUri(context, apk), "application/vnd.android.package-archive")
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_ACTIVITY_NEW_TASK)
    context.startActivity(intent)
}

private fun shareApk(context: Context, apk: File) {
    val type = if (apk.extension == "apk") "application/vnd.android.package-archive" else "application/octet-stream"
    val intent = Intent(Intent.ACTION_SEND)
        .setType(type)
        .putExtra(Intent.EXTRA_STREAM, apkUri(context, apk))
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    context.startActivity(Intent.createChooser(intent, context.getString(R.string.export_share_file, apk.name)))
}

/** Checkboxes for the common permissions plus free-form ones (full names, e.g. android.permission.BLUETOOTH_CONNECT). */
@Composable
private fun PermissionsSection(permissions: List<String>, onChange: (List<String>) -> Unit) {
    var custom by remember { mutableStateOf("") }
    fun addCustom() {
        val name = custom.trim()
        if (name.isNotEmpty()) onChange((permissions + name).distinct())
        custom = ""
    }
    FormSection(stringResource(R.string.export_section_permissions)) {
        AppPermission.entries.forEach { permission ->
            SwitchRow(
                title = permission.displayName,
                subtitle = if (permission.runtime) stringResource(R.string.export_permission_runtime, permission.description) else permission.description,
                checked = permission.isIn(permissions),
                onCheckedChange = { enabled -> onChange(AppPermission.toggle(permissions, permission, enabled)) },
            )
        }
        AppPermission.custom(permissions).forEach { name ->
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(name, style = MaterialTheme.typography.bodySmall, modifier = Modifier.weight(1f))
                ToolbarIconButton(Icons.Filled.Close, stringResource(R.string.settings_repo_remove, name), onClick = { onChange(permissions - name) })
            }
        }
        // The field has its label above it: align the button with the 36 dp input box, not the whole column.
        Row(verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            NfTextField(
                value = custom,
                onValueChange = { custom = it },
                label = stringResource(R.string.export_other_permission),
                placeholder = "android.permission.BLUETOOTH_CONNECT",
                monospace = true,
                imeAction = androidx.compose.ui.text.input.ImeAction.Done,
                keyboardActions = androidx.compose.foundation.text.KeyboardActions(onDone = { addCustom() }),
                modifier = Modifier.weight(1f),
            )
            Box(Modifier.height(36.dp), contentAlignment = Alignment.Center) {
                CompactButton(stringResource(R.string.action_add), onClick = ::addCustom)
            }
        }
        Text(
            stringResource(R.string.export_permissions_hint),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
    }
}
