package io.nativeforge.app.ui.home

import android.content.Context
import android.content.Intent
import io.nativeforge.app.R
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import android.net.Uri
import android.os.Build
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.automirrored.filled.KeyboardArrowRight
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.runtime.derivedStateOf
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import io.nativeforge.core.ui.component.NfSnackbarHost
import io.nativeforge.core.ui.component.centringPadding
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.Tag
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Cast
import androidx.compose.material.icons.filled.CastConnected
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Code
import androidx.compose.material.icons.filled.Download
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.Inventory2
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Terminal
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.core.content.FileProvider
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.di.homeViewModel
import io.nativeforge.app.run.ProgramRunner
import io.nativeforge.app.storage.DeviceFolders
import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.app.ui.progress.TaskStatus
import io.nativeforge.app.ui.progress.TaskStatusView
import io.nativeforge.core.ui.component.NfConfirmDialog
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.app.widget.ProjectWidgetPinning
import io.nativeforge.app.widget.WidgetImages
import java.io.File

@Composable
fun HomeScreen(
    onOpenProject: (String) -> Unit,
    onOpenPackages: () -> Unit,
    onOpenSettings: () -> Unit,
    onOpenRemote: () -> Unit = {},
) {
    val container = appContainer()
    val remote by container.remoteAccess.state.collectAsStateWithLifecycle()
    val viewModel: HomeViewModel = viewModel(factory = viewModelFactory { initializer { container.homeViewModel() } })
    val state by viewModel.state.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val snackbar = remember { SnackbarHostState() }
    var showNewProject by rememberSaveable { mutableStateOf(false) }
    var showClone by rememberSaveable { mutableStateOf(false) }
    var pendingDelete by remember { mutableStateOf<Project?>(null) }
    var pendingAppearance by remember { mutableStateOf<Project?>(null) }
    var pendingDuplicate by remember { mutableStateOf<Project?>(null) }
    // Key of the project whose widget settings are open; the project itself is read from the
    // list, so the dialog shows a newly picked image.
    var widgetProjectKey by rememberSaveable { mutableStateOf<String?>(null) }
    val pickWidgetImage = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        val project = state.projects.firstOrNull { it.project.key == widgetProjectKey }?.project
        if (uri != null && project != null) {
            viewModel.setWidgetImage(project) { target -> WidgetImages.import({ context.contentResolver.openInputStream(uri) }, target) }
        }
    }
    var query by rememberSaveable { mutableStateOf("") }
    val workspaceNames = remember(state.projects) { state.projects.filterNot { it.project.isExternal }.map { it.project.name }.toSet() }
    val listState = rememberLazyGridState()

    // Folders of the device: the system picker, the permission to reach files and the
    // copy fallback for folders that cannot be built in place.
    var pickPurpose by rememberSaveable { mutableStateOf(FolderPurpose.OPEN_PROJECT) }
    var accessPurpose by remember { mutableStateOf<FolderPurpose?>(null) }
    var pendingCopy by remember { mutableStateOf<Uri?>(null) }
    var newProjectParent by rememberSaveable { mutableStateOf<String?>(null) }
    val folderPicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        val path = DeviceFolders.pathOf(context, uri)?.takeIf { DeviceFolders.hasStorageAccess(context) }
        when (pickPurpose) {
            FolderPurpose.OPEN_PROJECT -> if (path != null) viewModel.openFolder(path, onOpenProject) else pendingCopy = uri
            FolderPurpose.NEW_PROJECT_LOCATION -> if (path != null) {
                newProjectParent = path.path
            } else {
                viewModel.showMessage(context.getString(R.string.home_choose_folder_hint))
            }
        }
    }
    val permissionRequest = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        folderPicker.launch(null)
    }
    val allFilesRequest = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        folderPicker.launch(null)
    }
    // The same access for projects the user already has in such folders.
    var storageAccess by remember { mutableStateOf(DeviceFolders.hasStorageAccess(context)) }
    LifecycleEventEffect(Lifecycle.Event.ON_START) {
        val access = DeviceFolders.hasStorageAccess(context)
        if (access != storageAccess) {
            storageAccess = access
            viewModel.refresh()
        }
    }
    val openAppSettings = { context.startActivity(DeviceFolders.appSettingsIntent(context)) }
    // "Save code as .zip": the system's save dialog, so the archive lands where a file manager sees it.
    var pendingZip by remember { mutableStateOf<Project?>(null) }
    val saveZip = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { uri ->
        val project = pendingZip
        if (uri != null && project != null) viewModel.saveSourceZip(project) { context.contentResolver.openOutputStream(uri) }
        pendingZip = null
    }
    val pickFolder: (FolderPurpose) -> Unit = { purpose ->
        pickPurpose = purpose
        if (DeviceFolders.hasStorageAccess(context)) folderPicker.launch(null) else accessPurpose = purpose
    }

    LaunchedEffect(state.message) {
        state.message?.let {
            snackbar.showSnackbar(it)
            viewModel.consumeMessage()
        }
    }

    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)) {
        // Hidden from TalkBack while "New project" covers it.
        Column(Modifier.fillMaxSize().then(if (showNewProject) Modifier.clearAndSetSemantics {} else Modifier)) {
            CompactTopBar(
                title = "NativeForge",
                subtitle = stringResource(R.string.home_subtitle),
                actions = {
                    // App-wide tools only: the project actions (new, open, clone) live once, in the content below.
                    ToolbarIconButton(Icons.Filled.Terminal, stringResource(R.string.common_terminal), { ProgramRunner.openShell(context, container) })
                    ToolbarIconButton(Icons.Filled.Inventory2, stringResource(R.string.common_packages), onOpenPackages)
                    ToolbarIconButton(
                        if (remote.running) Icons.Filled.CastConnected else Icons.Filled.Cast,
                        stringResource(R.string.home_remote_access),
                        onOpenRemote,
                        highlighted = remote.running,
                    )
                    ToolbarIconButton(Icons.Filled.Settings, stringResource(R.string.settings_title), onOpenSettings)
                },
            )
            var consentOpen by remember { mutableStateOf(false) }
            ToolchainBanner(state.toolchain, onInstall = { consentOpen = true }, onCancel = viewModel::cancelToolchainInstall)
            state.busy?.let { BusyBanner(it) }
            if (consentOpen) ToolchainConsentDialog(onAccept = { consentOpen = false; viewModel.installToolchain() }, onDecline = { consentOpen = false })
            if (state.openedFolders > 0 && !storageAccess) StorageAccessBanner(state.openedFolders, openAppSettings)
            if (state.projects.isEmpty()) {
                NoProjects(
                    onNewProject = { showNewProject = true },
                    onOpenFolder = { pickFolder(FolderPurpose.OPEN_PROJECT) },
                    onClone = { showClone = true },
                )
            } else {
                val shown = remember(state.projects, query) {
                    val words = query.trim().lowercase().split(' ').filter(String::isNotEmpty)
                    state.projects.filter { summary -> words.all { word -> summary.searchText.contains(word) } }
                }
                // A phone shows one column of projects; a tablet as many as fit (cards at least
                // 340dp wide), and the whole list stays centred and at most 1200dp wide.
                BoxWithConstraints(Modifier.fillMaxSize()) {
                    val side = centringPadding(maxWidth, HomeMaxWidth, 12.dp)
                    // The start actions fit in one row only when the summary of "New project" isn't cut.
                    val wide = maxWidth - side * 2 >= StartActionsRowWidth
                    LazyVerticalGrid(
                        columns = GridCells.Adaptive(ProjectCardMinWidth),
                        modifier = Modifier.fillMaxSize(),
                        state = listState,
                        contentPadding = PaddingValues(start = side, end = side, top = 12.dp, bottom = 88.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        item(key = "start", span = { GridItemSpan(maxLineSpan) }) {
                            StartActions(
                                onNewProject = { showNewProject = true },
                                onOpenFolder = { pickFolder(FolderPurpose.OPEN_PROJECT) },
                                onClone = { showClone = true },
                                modifier = Modifier.padding(bottom = 10.dp),
                                inOneRow = wide,
                            )
                        }
                        item(key = "header", span = { GridItemSpan(maxLineSpan) }) {
                            ProjectsHeader(
                                count = state.projects.size,
                                query = query,
                                onQueryChange = { query = it },
                                searchable = state.projects.size > SEARCH_FROM,
                            )
                        }
                        items(shown, key = { it.project.root.path }) { summary ->
                            ProjectCard(
                                summary = summary,
                                onOpen = { onOpenProject(summary.project.key) },
                                onDelete = { pendingDelete = summary.project },
                                onSaveZip = {
                                    pendingZip = summary.project
                                    saveZip.launch(SourceArchive.fileName(summary.project))
                                },
                                onShareZip = { viewModel.shareSourceZip(summary.project) { zip -> shareSourceZip(context, zip) } },
                                onAppearance = { pendingAppearance = summary.project },
                                onWidget = { widgetProjectKey = summary.project.key },
                                onDuplicate = { pendingDuplicate = summary.project },
                                onToggleReadOnly = { viewModel.setReadOnly(summary.project, !summary.project.config.readOnly) },
                            )
                        }
                        if (shown.isEmpty()) {
                            item(key = "none", span = { GridItemSpan(maxLineSpan) }) {
                                Text(
                                    stringResource(R.string.home_no_match, query.trim()),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                    modifier = Modifier.padding(vertical = 16.dp, horizontal = 4.dp),
                                )
                            }
                        }
                    }
                }
            }
        }
        // Once the big "New project" button scrolls away, the same action stays at hand.
        val startVisible by remember { derivedStateOf { listState.firstVisibleItemIndex == 0 } }
        AnimatedVisibility(
            visible = state.projects.isNotEmpty() && !startVisible && !showNewProject,
            enter = fadeIn() + scaleIn(),
            exit = fadeOut() + scaleOut(),
            modifier = Modifier.align(Alignment.BottomEnd).navigationBarsPadding().padding(16.dp),
        ) {
            ExtendedFloatingActionButton(
                onClick = { showNewProject = true },
                icon = { Icon(Icons.Filled.Add, contentDescription = null, tint = MaterialTheme.colorScheme.primary) },
                text = { Text(stringResource(R.string.home_new_project)) },
                containerColor = MaterialTheme.colorScheme.surfaceContainerHigh,
                contentColor = MaterialTheme.colorScheme.onSurface,
                shape = MaterialTheme.shapes.large,
                modifier = Modifier.border(1.dp, MaterialTheme.colorScheme.outlineVariant, MaterialTheme.shapes.large),
            )
        }
        // "New project" is a full screen over the list; the folder picker and storage dialogs stay here.
        AnimatedVisibility(
            visible = showNewProject,
            enter = fadeIn() + slideInHorizontally { it / 4 },
            exit = fadeOut() + slideOutHorizontally { it / 4 },
        ) {
            NewProjectScreen(
                existingNames = workspaceNames,
                location = newProjectParent?.let(::File),
                onChooseLocation = { pickFolder(FolderPurpose.NEW_PROJECT_LOCATION) },
                onResetLocation = { newProjectParent = null },
                onBack = { showNewProject = false },
                onCreate = { name, template, options, parent ->
                    showNewProject = false
                    viewModel.createProject(name, template, options, parent, onOpenProject)
                },
                io = container.dispatchers.io,
            )
        }
        NfSnackbarHost(snackbar, Modifier.align(Alignment.BottomCenter).navigationBarsPadding())
    }

    accessPurpose?.let { purpose ->
        StorageAccessDialog(
            purpose = purpose,
            onAllow = {
                accessPurpose = null
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && DeviceFolders.needsAllFilesAccess(context)) {
                    allFilesRequest.launch(DeviceFolders.allFilesIntent(context))
                } else {
                    permissionRequest.launch(DeviceFolders.PERMISSIONS)
                }
            },
            onCopyInstead = { accessPurpose = null; folderPicker.launch(null) },
            onDismiss = { accessPurpose = null },
        )
    }

    pendingCopy?.let { uri ->
        val folderName = remember(uri) { DeviceFolders.nameOf(context, uri) ?: context.getString(R.string.home_imported_folder) }
        ImportCopyDialog(
            folderName = folderName,
            onPhoneStorage = DeviceFolders.pathOf(context, uri) != null,
            onImport = {
                pendingCopy = null
                val name = projectNameForCopy(folderName, workspaceNames)
                viewModel.importCopy({ target, onFile -> DeviceFolders.copyTree(context, uri, target, onFile = onFile) }, name, onOpenProject)
            },
            onOpenSettings = { pendingCopy = null; openAppSettings() },
            onDismiss = { pendingCopy = null },
        )
    }

    if (showClone || state.clone != null) {
        CloneDialog(
            existingNames = state.projects.map { it.project.name }.toSet(),
            state = state.clone,
            onClone = { url, name, branch, credentials ->
                viewModel.cloneRepository(url, name, branch, credentials) { cloned ->
                    showClone = false
                    onOpenProject(cloned)
                }
            },
            onCancel = viewModel::cancelClone,
            onDismiss = { showClone = false; viewModel.dismissClone() },
        )
    }

    pendingAppearance?.let { project ->
        ProjectAppearanceDialog(
            name = project.name,
            runtime = project.config.runtime,
            initial = project.config.appearance,
            onDismiss = { pendingAppearance = null },
            onConfirm = { appearance ->
                viewModel.setAppearance(project, appearance)
                pendingAppearance = null
            },
        )
    }
    widgetProjectKey?.let { key -> state.projects.firstOrNull { it.project.key == key }?.project }?.let { project ->
        ProjectWidgetDialog(
            project = project,
            imageVersion = state.widgetImageVersion,
            canPin = remember { ProjectWidgetPinning.isSupported(context) },
            onPickImage = { pickWidgetImage.launch("image/*") },
            onUseIcon = { viewModel.clearWidgetImage(project) },
            onAddToHomeScreen = {
                if (!ProjectWidgetPinning.request(context, project)) viewModel.showMessage(context.getString(R.string.widget_pin_refused))
                widgetProjectKey = null
            },
            onDismiss = { widgetProjectKey = null },
        )
    }
    pendingDuplicate?.let { project ->
        var name by remember(project) { mutableStateOf("") }
        LaunchedEffect(project) { name = viewModel.copyName(project) }
        NfDialog(
            title = stringResource(R.string.home_duplicate_title, project.name),
            onDismiss = { pendingDuplicate = null },
            maxWidth = 440.dp,
            actions = {
                DialogSecondaryButton(stringResource(R.string.action_cancel)) { pendingDuplicate = null }
                DialogPrimaryButton(stringResource(R.string.home_duplicate_confirm), onClick = {
                    pendingDuplicate = null
                    viewModel.duplicateProject(project, name, onOpenProject)
                }, enabled = name.isNotBlank())
            },
        ) {
            NfTextField(
                value = name,
                onValueChange = { name = it },
                label = stringResource(R.string.clone_project_name),
                supportingText = stringResource(R.string.home_duplicate_hint),
                modifier = Modifier.padding(14.dp),
            )
        }
    }
    pendingDelete?.let { project ->
        NfConfirmDialog(
            title = if (project.isExternal) stringResource(R.string.home_remove_project_title, project.name) else stringResource(R.string.home_delete_project_title, project.name),
            message = if (project.isExternal) {
                stringResource(R.string.home_remove_project_message, project.root.path)
            } else {
                stringResource(R.string.home_delete_project_message)
            },
            confirmLabel = if (project.isExternal) stringResource(R.string.action_remove) else stringResource(R.string.action_delete),
            destructive = !project.isExternal,
            onConfirm = { viewModel.deleteProject(project); pendingDelete = null },
            onDismiss = { pendingDelete = null },
        )
    }
}

/**
 * Explicit, opt-in consent before downloading executables (F-Droid inclusion policy):
 * the programs come from the Termux repository, not from the app store.
 */
@Composable
private fun ToolchainConsentDialog(onAccept: () -> Unit, onDecline: () -> Unit) {
    io.nativeforge.core.ui.component.NfDialog(
        title = stringResource(R.string.home_toolchain_consent_title),
        onDismiss = onDecline,
        maxWidth = 480.dp,
        actions = {
            io.nativeforge.core.ui.component.DialogSecondaryButton(stringResource(R.string.action_not_now), onDecline)
            DialogPrimaryButton(stringResource(R.string.action_download), onAccept)
        },
    ) {
        Text(
            stringResource(R.string.home_toolchain_consent_message),
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(14.dp),
        )
    }
}

@Composable
internal fun ToolchainBanner(status: ToolchainStatus, onInstall: () -> Unit, onCancel: () -> Unit) {
    if (status == ToolchainStatus.Ready) return
    Surface(color = MaterialTheme.colorScheme.surfaceContainerHigh) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.Build, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(8.dp))
                Text(stringResource(R.string.home_toolchain_title), style = MaterialTheme.typography.titleSmall, modifier = Modifier.weight(1f))
                when (status) {
                    is ToolchainStatus.Missing -> DialogPrimaryButton(stringResource(R.string.action_install), onInstall)
                    is ToolchainStatus.Failed -> DialogPrimaryButton(stringResource(R.string.action_retry), onInstall)
                    is ToolchainStatus.Installing -> DialogSecondaryButton(stringResource(R.string.action_cancel), onCancel)
                    ToolchainStatus.Ready -> Unit
                }
            }
            when (status) {
                is ToolchainStatus.Missing -> Text(
                    stringResource(R.string.home_toolchain_missing_hint),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                is ToolchainStatus.Installing -> TaskStatusView(status.status)
                is ToolchainStatus.Failed -> Text(status.message, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
                ToolchainStatus.Ready -> Unit
            }
        }
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

/** An action on a project that takes a while, over the list until it ends. */
@Composable
private fun BusyBanner(status: TaskStatus) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainerHigh) {
        TaskStatusView(status, Modifier.padding(horizontal = 12.dp, vertical = 8.dp))
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

/** Projects in shared storage that are missing or incomplete until the user gives access to files again. */
@Composable
private fun StorageAccessBanner(count: Int, onAllow: () -> Unit) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainerHigh) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(
                pluralStringResource(R.plurals.home_folders_need_access, count, count),
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.weight(1f),
            )
            Spacer(Modifier.width(8.dp))
            DialogPrimaryButton(stringResource(R.string.folder_allow_access), onAllow)
        }
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

/** The search field appears once the list is long enough to need it. */
private const val SEARCH_FROM = 5

/** Narrowest a project card gets on a tablet before the list drops a column. */
private val ProjectCardMinWidth = 340.dp

/** Narrowest list in which "New project", "Open folder" and "Clone" share one row. */
private val StartActionsRowWidth = 960.dp

/** Widest the home list gets: beyond it, the extra room goes to the margins. */
private val HomeMaxWidth = 1200.dp

/**
 * The ways to start: "New project" as the main, filled action, with opening a folder and
 * cloning a repository as smaller tiles beside each other.
 */
@Composable
private fun StartActions(
    onNewProject: () -> Unit,
    onOpenFolder: () -> Unit,
    onClone: () -> Unit,
    modifier: Modifier = Modifier,
    /** Wide screens: the three actions side by side instead of one button over two tiles. */
    inOneRow: Boolean = false,
) {
    if (inOneRow) {
        Row(modifier.fillMaxWidth().height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            NewProjectTile(onNewProject, Modifier.weight(1.2f).fillMaxHeight())
            ActionTile(Icons.Filled.FolderOpen, stringResource(R.string.home_open_folder), stringResource(R.string.home_open_folder_summary), onOpenFolder, Modifier.weight(1f).fillMaxHeight())
            ActionTile(Icons.Filled.Download, stringResource(R.string.home_clone), stringResource(R.string.home_clone_summary), onClone, Modifier.weight(1f).fillMaxHeight())
        }
        return
    }
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        NewProjectTile(onNewProject, Modifier.fillMaxWidth())
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.height(IntrinsicSize.Min)) {
            ActionTile(Icons.Filled.FolderOpen, stringResource(R.string.home_open_folder), stringResource(R.string.home_open_folder_summary), onOpenFolder, Modifier.weight(1f).fillMaxHeight())
            ActionTile(Icons.Filled.Download, stringResource(R.string.home_clone), stringResource(R.string.home_clone_summary), onClone, Modifier.weight(1f).fillMaxHeight())
        }
    }
}

@Composable
private fun NewProjectTile(onNewProject: () -> Unit, modifier: Modifier) {
    // Same look as the other tiles, only larger: the first place to look, without a bright fill.
    val colors = MaterialTheme.colorScheme
    Surface(
        onClick = onNewProject,
        shape = MaterialTheme.shapes.large,
        color = colors.surfaceContainerLow,
        border = BorderStroke(1.dp, colors.outlineVariant),
        modifier = modifier,
    ) {
        Row(Modifier.padding(horizontal = 12.dp, vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
            Surface(shape = MaterialTheme.shapes.medium, color = colors.primary.copy(alpha = 0.12f), modifier = Modifier.size(38.dp)) {
                Box(contentAlignment = Alignment.Center) {
                    Icon(Icons.Filled.Add, contentDescription = null, tint = colors.primary, modifier = Modifier.size(22.dp))
                }
            }
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Text(stringResource(R.string.home_new_project), style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                Text(
                    stringResource(R.string.home_new_project_summary),
                    style = MaterialTheme.typography.labelSmall,
                    color = colors.onSurfaceVariant,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Icon(Icons.AutoMirrored.Filled.KeyboardArrowRight, contentDescription = null, tint = colors.onSurfaceVariant)
        }
    }
}

@Composable
private fun ActionTile(icon: ImageVector, title: String, subtitle: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val colors = MaterialTheme.colorScheme
    Surface(
        onClick = onClick,
        shape = MaterialTheme.shapes.large,
        color = colors.surfaceContainerLow,
        border = BorderStroke(1.dp, colors.outlineVariant),
        modifier = modifier,
    ) {
        Row(Modifier.padding(10.dp), verticalAlignment = Alignment.CenterVertically) {
            Surface(shape = MaterialTheme.shapes.medium, color = colors.primary.copy(alpha = 0.12f), modifier = Modifier.size(32.dp)) {
                Box(contentAlignment = Alignment.Center) { Icon(icon, contentDescription = null, tint = colors.primary, modifier = Modifier.size(18.dp)) }
            }
            Spacer(Modifier.width(10.dp))
            Column {
                Text(title, style = MaterialTheme.typography.titleSmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(subtitle, style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }
    }
}

@Composable
private fun ProjectsHeader(count: Int, query: String, onQueryChange: (String) -> Unit, searchable: Boolean) {
    Column(Modifier.fillMaxWidth().padding(bottom = 2.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth().padding(start = 2.dp)) {
            // Title and count on the left, "most recent first" at the right edge.
            Row(Modifier.weight(1f), verticalAlignment = Alignment.CenterVertically) {
                Text(stringResource(R.string.home_projects), style = MaterialTheme.typography.titleSmall, modifier = Modifier.weight(1f, fill = false))
                Spacer(Modifier.width(6.dp))
                Tag("$count", color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            Text(stringResource(R.string.home_most_recent_first), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        if (searchable || query.isNotEmpty()) {
            NfTextField(
                value = query,
                onValueChange = onQueryChange,
                placeholder = stringResource(R.string.home_search_placeholder),
                modifier = Modifier.widthIn(max = 480.dp),
            )
        }
    }
}

/** Shown while there are no projects: what NativeForge does and the ways to start. */
@Composable
internal fun NoProjects(onNewProject: () -> Unit, onOpenFolder: () -> Unit, onClone: () -> Unit) {
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp, vertical = 24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Surface(shape = MaterialTheme.shapes.extraLarge, color = MaterialTheme.colorScheme.primary.copy(alpha = 0.12f), modifier = Modifier.size(64.dp)) {
            Box(contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Code, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(34.dp))
            }
        }
        Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(stringResource(R.string.home_welcome_title), style = MaterialTheme.typography.titleLarge, textAlign = TextAlign.Center)
            Text(
                stringResource(R.string.home_welcome_message),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
                modifier = Modifier.widthIn(max = 480.dp),
            )
        }
        StartActions(onNewProject, onOpenFolder, onClone, Modifier.widthIn(max = 480.dp))
    }
}

/** Offers a source archive from the app's exports folder to other apps (mail, chat, Drive…). */
private fun shareSourceZip(context: Context, zip: File) {
    val uri = FileProvider.getUriForFile(context, "${context.packageName}.files", zip)
    val intent = Intent(Intent.ACTION_SEND)
        .setType("application/zip")
        .putExtra(Intent.EXTRA_STREAM, uri)
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    context.startActivity(Intent.createChooser(intent, context.getString(R.string.home_share_zip_title, zip.name)))
}
