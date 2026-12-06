package io.nativeforge.app.ui.home

import android.net.Uri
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
import androidx.compose.foundation.lazy.rememberLazyListState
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
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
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
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.run.ProgramRunner
import io.nativeforge.app.storage.DeviceFolders
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.ProgressBar
import io.nativeforge.core.ui.component.NfConfirmDialog
import io.nativeforge.core.ui.component.ToolbarIconButton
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
    val viewModel: HomeViewModel = viewModel(factory = viewModelFactory { initializer { HomeViewModel(container) } })
    val state by viewModel.state.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val snackbar = remember { SnackbarHostState() }
    var showNewProject by rememberSaveable { mutableStateOf(false) }
    var showClone by rememberSaveable { mutableStateOf(false) }
    var pendingDelete by remember { mutableStateOf<Project?>(null) }
    var query by rememberSaveable { mutableStateOf("") }
    val workspaceNames = remember(state.projects) { state.projects.filterNot { it.project.isExternal }.map { it.project.name }.toSet() }
    val listState = rememberLazyListState()

    // Folders of the device: the system picker, the "Files and media" permission and the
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
                viewModel.showMessage("Choose a folder on the phone's storage or SD card, and allow access to files")
            }
        }
    }
    val permissionRequest = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        folderPicker.launch(null)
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
                subtitle = "C/C++ on Android",
                actions = {
                    // App-wide tools only: the project actions (new, open, clone) live once, in the content below.
                    ToolbarIconButton(Icons.Filled.Terminal, "Terminal", { ProgramRunner.openShell(context, container) })
                    ToolbarIconButton(Icons.Filled.Inventory2, "Packages", onOpenPackages)
                    ToolbarIconButton(
                        if (remote.running) Icons.Filled.CastConnected else Icons.Filled.Cast,
                        "Remote access (use from a computer's browser)",
                        onOpenRemote,
                        highlighted = remote.running,
                    )
                    ToolbarIconButton(Icons.Filled.Settings, "Settings", onOpenSettings)
                },
            )
            var consentOpen by remember { mutableStateOf(false) }
            ToolchainBanner(state.toolchain, onInstall = { consentOpen = true })
            if (consentOpen) ToolchainConsentDialog(onAccept = { consentOpen = false; viewModel.installToolchain() }, onDecline = { consentOpen = false })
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
                LazyColumn(
                    Modifier.fillMaxSize(),
                    state = listState,
                    contentPadding = PaddingValues(start = 12.dp, end = 12.dp, top = 12.dp, bottom = 88.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    item(key = "start") {
                        StartActions(
                            onNewProject = { showNewProject = true },
                            onOpenFolder = { pickFolder(FolderPurpose.OPEN_PROJECT) },
                            onClone = { showClone = true },
                            modifier = Modifier.padding(bottom = 10.dp),
                        )
                    }
                    item(key = "header") {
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
                        )
                    }
                    if (shown.isEmpty()) {
                        item(key = "none") {
                            Text(
                                "No project matches \"${query.trim()}\".",
                                style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                                modifier = Modifier.padding(vertical = 16.dp, horizontal = 4.dp),
                            )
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
                text = { Text("New project") },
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
            )
        }
        NfSnackbarHost(snackbar, Modifier.align(Alignment.BottomCenter).navigationBarsPadding())
    }

    accessPurpose?.let { purpose ->
        StorageAccessDialog(
            purpose = purpose,
            onAllow = { accessPurpose = null; permissionRequest.launch(DeviceFolders.PERMISSIONS) },
            onCopyInstead = { accessPurpose = null; folderPicker.launch(null) },
            onDismiss = { accessPurpose = null },
        )
    }

    pendingCopy?.let { uri ->
        val folderName = remember(uri) { DeviceFolders.nameOf(context, uri) ?: "Imported" }
        ImportCopyDialog(
            folderName = folderName,
            onPhoneStorage = DeviceFolders.pathOf(context, uri) != null,
            onImport = {
                pendingCopy = null
                val name = projectNameForCopy(folderName, workspaceNames)
                viewModel.importCopy({ target -> DeviceFolders.copyTree(context, uri, target) }, name, onOpenProject)
            },
            onOpenSettings = { pendingCopy = null; context.startActivity(DeviceFolders.appSettingsIntent(context)) },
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

    pendingDelete?.let { project ->
        NfConfirmDialog(
            title = if (project.isExternal) "Remove ${project.name} from the list?" else "Delete ${project.name}?",
            message = if (project.isExternal) {
                "The folder ${project.root.path} and its files stay on your phone; only NativeForge's build files are removed. Open it again at any time."
            } else {
                "The project folder and all its files are removed. This cannot be undone."
            },
            confirmLabel = if (project.isExternal) "Remove" else "Delete",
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
        title = "Download the compiler toolchain?",
        onDismiss = onDecline,
        maxWidth = 480.dp,
        actions = {
            io.nativeforge.core.ui.component.DialogSecondaryButton("Not now", onDecline)
            DialogPrimaryButton("Download", onAccept)
        },
    ) {
        Text(
            "NativeForge will download clang, clangd, clang-format, CMake, Ninja, Make, their libraries and a terminal " +
                "with bash, coreutils, nano and curl (about 170 MB) from the Termux package repository (packages-cf.termux.dev, or packages.termux.dev when it fails) and run them on this device.\n\n" +
                "These programs are free software, but they are not built or checked by F-Droid or by the store you " +
                "installed NativeForge from. Downloading them bypasses those checks. Libraries you add to a project later " +
                "are downloaded the same way.\n\nYou can keep using the editor without them; building and running needs them.",
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(14.dp),
        )
    }
}

@Composable
private fun ToolchainBanner(status: ToolchainStatus, onInstall: () -> Unit) {
    if (status == ToolchainStatus.Ready) return
    Surface(color = MaterialTheme.colorScheme.surfaceContainerHigh) {
        Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Filled.Build, contentDescription = null, tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(8.dp))
                Text("Compiler toolchain", style = MaterialTheme.typography.titleSmall, modifier = Modifier.weight(1f))
                when (status) {
                    is ToolchainStatus.Missing -> DialogPrimaryButton("Install", onInstall)
                    is ToolchainStatus.Failed -> DialogPrimaryButton("Retry", onInstall)
                    else -> Unit
                }
            }
            when (status) {
                is ToolchainStatus.Missing -> Text(
                    "Clang, CMake, Ninja, Make and bash are downloaded once (about 170 MB) and run fully on your device.",
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                is ToolchainStatus.Installing -> {
                    Text(status.message, style = MaterialTheme.typography.bodySmall)
                    ProgressBar(status.progress, Modifier.fillMaxWidth())
                }
                is ToolchainStatus.Failed -> Text(status.message, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
                ToolchainStatus.Ready -> Unit
            }
        }
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

/** The search field appears once the list is long enough to need it. */
private const val SEARCH_FROM = 5

/**
 * The ways to start: "New project" as the main, filled action, with opening a folder and
 * cloning a repository as smaller tiles beside each other.
 */
@Composable
private fun StartActions(onNewProject: () -> Unit, onOpenFolder: () -> Unit, onClone: () -> Unit, modifier: Modifier = Modifier) {
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        // Same look as the tiles below, only larger: the first place to look, without a bright fill.
        val colors = MaterialTheme.colorScheme
        Surface(
            onClick = onNewProject,
            shape = MaterialTheme.shapes.large,
            color = colors.surfaceContainerLow,
            border = BorderStroke(1.dp, colors.outlineVariant),
            modifier = Modifier.fillMaxWidth(),
        ) {
            Row(Modifier.padding(horizontal = 12.dp, vertical = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                Surface(shape = MaterialTheme.shapes.medium, color = colors.primary.copy(alpha = 0.12f), modifier = Modifier.size(38.dp)) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(Icons.Filled.Add, contentDescription = null, tint = colors.primary, modifier = Modifier.size(22.dp))
                    }
                }
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text("New project", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Text(
                        "Templates and examples: console, raylib, SDL, LVGL, OpenGL ES",
                        style = MaterialTheme.typography.labelSmall,
                        color = colors.onSurfaceVariant,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                Icon(Icons.AutoMirrored.Filled.KeyboardArrowRight, contentDescription = null, tint = colors.onSurfaceVariant)
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.height(IntrinsicSize.Min)) {
            ActionTile(Icons.Filled.FolderOpen, "Open folder", "From the phone", onOpenFolder, Modifier.weight(1f).fillMaxHeight())
            ActionTile(Icons.Filled.Download, "Clone", "Git repository", onClone, Modifier.weight(1f).fillMaxHeight())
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
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(start = 2.dp)) {
            Text("Projects", style = MaterialTheme.typography.titleSmall, modifier = Modifier.weight(1f, fill = false))
            Spacer(Modifier.width(6.dp))
            Tag("$count", color = MaterialTheme.colorScheme.onSurfaceVariant)
            Spacer(Modifier.weight(1f))
            Text("Most recent first", style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        if (searchable || query.isNotEmpty()) {
            NfTextField(value = query, onValueChange = onQueryChange, placeholder = "Search by name, language or library")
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
            Text("Write C and C++ on your phone", style = MaterialTheme.typography.titleLarge, textAlign = TextAlign.Center)
            Text(
                "Build and run console programs, games and graphical apps on this device, then export them as an " +
                    "Android app or a web page.",
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                textAlign = TextAlign.Center,
            )
        }
        StartActions(onNewProject, onOpenFolder, onClone, Modifier.widthIn(max = 480.dp))
    }
}
