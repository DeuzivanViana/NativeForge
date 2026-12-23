package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import androidx.compose.ui.res.stringResource
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.Redo
import androidx.compose.material.icons.automirrored.filled.Undo
import androidx.compose.material.icons.filled.Close
import androidx.compose.material.icons.filled.Error
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Check
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Save
import androidx.compose.material.icons.filled.Stop
import androidx.compose.material.icons.filled.Warning
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DrawerValue
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalDrawerSheet
import androidx.compose.material3.ModalNavigationDrawer
import androidx.compose.material3.SnackbarHostState
import io.nativeforge.core.ui.component.NfSnackbarHost
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.VerticalDivider
import androidx.compose.material3.rememberDrawerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.run.ProgramRunner
import io.nativeforge.core.build.diagnostics.Severity
import io.nativeforge.core.build.system.CMakeProgram
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.LocalDiagnosticColors
import io.nativeforge.app.intel.IntelStatus
import io.nativeforge.app.ui.workspace.commands.GoToLineDialog
import io.nativeforge.app.ui.workspace.commands.HoverDialog
import io.nativeforge.app.ui.workspace.commands.KeyboardShortcuts
import io.nativeforge.app.ui.workspace.commands.PickerDialog
import io.nativeforge.app.ui.workspace.commands.PickerItem
import io.nativeforge.app.ui.workspace.commands.RenameDialog
import io.nativeforge.app.ui.workspace.commands.WorkspaceCommand
import io.nativeforge.feature.assets.AssetViewerDialog
import io.nativeforge.feature.editor.CodeActions
import io.nativeforge.feature.editor.CodeEditor
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorAccessoryBar
import io.nativeforge.feature.editor.EditorFontSize
import io.nativeforge.feature.editor.FindReplaceBar
import androidx.compose.runtime.DisposableEffect
import kotlinx.coroutines.launch
import java.io.File

@Composable
fun WorkspaceScreen(
    projectName: String,
    onBack: () -> Unit,
    onOpenPackages: () -> Unit,
    onExport: () -> Unit,
    onOpenSettings: () -> Unit,
) {
    val container = appContainer()
    val viewModel: WorkspaceViewModel = viewModel(
        key = "workspace-$projectName",
        factory = viewModelFactory { initializer { WorkspaceViewModel(container, projectName) } },
    )
    val state by viewModel.state.collectAsStateWithLifecycle()
    // projectName is the project's key: a folder name, or a path for folders opened from the device.
    val displayName = state.project?.name ?: File(projectName).name
    val settings by container.settings.settings.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val drawerState = rememberDrawerState(DrawerValue.Closed)
    val explorerSwipe = rememberExplorerSwipeConfig()
    val scope = rememberCoroutineScope()
    val snackbar = remember { SnackbarHostState() }
    var menuOpen by remember { mutableStateOf(false) }
    var newFileDialog by rememberSaveable { mutableStateOf(false) }
    var findOpen by rememberSaveable { mutableStateOf(false) }
    // Output panel height in dp; drag its header to resize, drag it (almost) shut to close it.
    var panelHeight by rememberSaveable { mutableFloatStateOf(PANEL_DEFAULT_HEIGHT_DP) }
    var panelRestoreHeight by rememberSaveable { mutableFloatStateOf(PANEL_DEFAULT_HEIGHT_DP) }
    val density = LocalDensity.current
    val maxPanelHeight = LocalConfiguration.current.screenHeightDp * 0.7f
    var librariesOpen by rememberSaveable { mutableStateOf(false) }
    var buildSettingsOpen by rememberSaveable { mutableStateOf(false) }
    var runTargetOpen by rememberSaveable { mutableStateOf(false) }
    var dockedExplorer by rememberSaveable { mutableStateOf(true) }
    var replaceMode by rememberSaveable { mutableStateOf(false) }
    var paletteOpen by remember { mutableStateOf(false) }
    var quickOpen by remember { mutableStateOf(false) }
    var goToLineOpen by remember { mutableStateOf(false) }
    var projectSearchOpen by rememberSaveable { mutableStateOf(false) }
    var renameFrom by remember { mutableStateOf<String?>(null) }
    var toggleExplorerRequest by remember { mutableStateOf(0) }
    // The caret position and undo state change with every key: only the small composables that
    // show them (UndoRedoButtons, CaretPosition) read them, so typing doesn't recompose this screen.
    val focusedEditor = if (state.splitOpen && state.splitFocused) viewModel.splitEditor else viewModel.editor

    LaunchedEffect(settings.codeIntelligence, settings.clangTidy) {
        viewModel.applyIntelSettings(settings.codeIntelligence, settings.clangTidy)
    }

    LaunchedEffect(state.message) {
        state.message?.let { snackbar.showSnackbar(it); viewModel.consumeMessage() }
    }
    // Leaving the project (back, a gesture, another screen or app) pauses this screen at once,
    // while its exit animation still runs: close the error tooltip and other editor popups now.
    LifecycleEventEffect(Lifecycle.Event.ON_PAUSE) {
        viewModel.editor.dismissPopups()
        viewModel.splitEditor.dismissPopups()
    }
    LifecycleEventEffect(Lifecycle.Event.ON_STOP) {
        if (settings.autoSave) viewModel.saveAll()
        viewModel.onAppHidden()
    }
    LifecycleEventEffect(Lifecycle.Event.ON_START) { viewModel.onAppShown() }
    // Back from a graphical program: show why it closed, if it reported a start-up error.
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) {
        viewModel.reportStartError(ProgramRunner.consumeStartError(context))
    }

    val startBuild: (Boolean) -> Unit = { run ->
        viewModel.build(runAfterBuild = run) { project, artifact ->
            ProgramRunner.run(context, container, project, artifact)?.let(viewModel::showMessage)
        }
    }
    val startTests: () -> Unit = {
        viewModel.buildTests { project, buildDir -> ProgramRunner.runTests(context, container, project, buildDir) }
    }
    // A cloned, copied or opened project asks once before its build scripts run (ProjectTrust).
    var trustRequest by remember { mutableStateOf<(() -> Unit)?>(null) }
    val whenTrusted: (() -> Unit) -> Unit = { action ->
        val project = state.project
        if (project != null && !container.projectTrust.isTrusted(project.root)) trustRequest = action else action()
    }
    val build: (Boolean) -> Unit = { run -> whenTrusted { startBuild(run) } }
    val isCMake = state.project?.config?.buildSystem?.let(ProgramTargets::supports) == true
    val cmakeOnly = stringResource(R.string.run_target_cmake_only)
    // Builds every target, then runs CTest or meson test in the terminal (CMake and Meson projects).
    val runTests: () -> Unit = {
        if (!isCMake) viewModel.showMessage(cmakeOnly) else if (state.buildStatus != BuildStatus.RUNNING) whenTrusted(startTests)
    }
    val chooseProgram: () -> Unit = {
        if (!isCMake) viewModel.showMessage(cmakeOnly) else viewModel.refreshConfig { runTargetOpen = true }
    }
    // A pinch zoom in either editor is saved, so Settings and both editors show the same size.
    val saveEditorFontSize: (Float) -> Unit = { size -> container.settings.update { it.withEditorFontSize(size) } }
    val leave = {
        viewModel.editor.dismissPopups()
        viewModel.splitEditor.dismissPopups()
        if (settings.autoSave) viewModel.saveAll()
        onBack()
    }

    /** Runs a command from a keyboard shortcut, the command palette or a menu. */
    val runCommand: (WorkspaceCommand) -> Unit = { command ->
        val editor = viewModel.focusedEditor
        when (command) {
            WorkspaceCommand.COMMAND_PALETTE -> paletteOpen = true
            WorkspaceCommand.QUICK_OPEN -> quickOpen = true
            WorkspaceCommand.SAVE -> viewModel.saveAll()
            WorkspaceCommand.BUILD -> if (state.buildStatus != BuildStatus.RUNNING) build(false)
            WorkspaceCommand.RUN -> if (state.buildStatus != BuildStatus.RUNNING) build(true)
            WorkspaceCommand.CANCEL_BUILD -> if (state.buildStatus == BuildStatus.RUNNING) viewModel.cancelBuild()
            WorkspaceCommand.CLEAN_BUILD -> viewModel.cleanBuild()
            WorkspaceCommand.RUN_TESTS -> runTests()
            WorkspaceCommand.CHOOSE_PROGRAM -> chooseProgram()
            WorkspaceCommand.FIND -> { replaceMode = false; findOpen = true }
            WorkspaceCommand.REPLACE -> { replaceMode = true; findOpen = true }
            WorkspaceCommand.SEARCH_IN_PROJECT -> projectSearchOpen = true
            WorkspaceCommand.FIND_NEXT -> editor.findNext()
            WorkspaceCommand.FIND_PREVIOUS -> editor.findPrevious()
            WorkspaceCommand.GO_TO_LINE -> goToLineOpen = true
            WorkspaceCommand.COMPLETE -> editor.requestCompletion()
            WorkspaceCommand.GO_TO_DEFINITION -> viewModel.goToDefinition()
            WorkspaceCommand.FIND_REFERENCES -> viewModel.findReferences()
            WorkspaceCommand.PARAMETER_HINTS -> viewModel.showParameterHints()
            WorkspaceCommand.RENAME -> renameFrom = editor.wordAtCaret()
            WorkspaceCommand.SHOW_HOVER -> viewModel.showHover()
            WorkspaceCommand.FORMAT -> viewModel.formatDocument()
            WorkspaceCommand.CONVERT_INDENTATION -> viewModel.convertIndentation()
            WorkspaceCommand.REANALYZE -> viewModel.reanalyzeProject()
            WorkspaceCommand.TOGGLE_COMMENT -> editor.toggleComment()
            WorkspaceCommand.DUPLICATE_LINE -> editor.duplicateLine()
            WorkspaceCommand.MOVE_LINE_UP -> editor.moveLines(down = false)
            WorkspaceCommand.MOVE_LINE_DOWN -> editor.moveLines(down = true)
            WorkspaceCommand.DELETE_LINE -> editor.deleteLine()
            WorkspaceCommand.NEXT_TAB -> viewModel.selectTab(1)
            WorkspaceCommand.PREVIOUS_TAB -> viewModel.selectTab(-1)
            WorkspaceCommand.CLOSE_TAB -> viewModel.closeActiveTab()
            WorkspaceCommand.NEW_FILE -> newFileDialog = true
            WorkspaceCommand.SPLIT_EDITOR -> viewModel.toggleSplit()
            WorkspaceCommand.FOCUS_OTHER_EDITOR -> viewModel.focusOtherEditor()
            WorkspaceCommand.TOGGLE_EXPLORER -> toggleExplorerRequest++
            WorkspaceCommand.TOGGLE_PANEL -> viewModel.togglePanel()
            WorkspaceCommand.TERMINAL -> ProgramRunner.openShell(context, container)
            WorkspaceCommand.ZOOM_IN, WorkspaceCommand.ZOOM_OUT -> container.settings.update {
                val delta = if (command == WorkspaceCommand.ZOOM_IN) 1 else -1
                it.withEditorFontSize(EditorFontSize.step(it.editor.fontSizeSp, delta).toFloat())
            }
            WorkspaceCommand.LIBRARIES -> viewModel.refreshConfig { librariesOpen = true }
            WorkspaceCommand.BUILD_SETTINGS -> viewModel.refreshConfig { buildSettingsOpen = true }
            WorkspaceCommand.TOGGLE_READ_ONLY -> viewModel.setReadOnly(!state.readOnly)
            WorkspaceCommand.PROGRAM_LOG -> viewModel.showProgramLog { ProgramRunner.readProgramLog() }
            WorkspaceCommand.EXPORT -> { viewModel.saveAll(); onExport() }
            WorkspaceCommand.PACKAGES -> onOpenPackages()
            WorkspaceCommand.SETTINGS -> onOpenSettings()
        }
    }
    val dialogOpen = paletteOpen || quickOpen || goToLineOpen || projectSearchOpen || renameFrom != null || newFileDialog ||
        librariesOpen || buildSettingsOpen || runTargetOpen || state.assetFile != null || state.diff != null || state.hoverText != null ||
        state.references != null || state.gitSheet != null || state.gitSignIn != null
    DisposableEffect(Unit) { onDispose { KeyboardShortcuts.handler = null } }
    KeyboardShortcuts.handler = handler@{ event ->
        // Dialogs handle their own keys (Enter, Esc, arrows).
        if (dialogOpen) return@handler false
        if (event.keyCode == android.view.KeyEvent.KEYCODE_ESCAPE && findOpen && event.action == android.view.KeyEvent.ACTION_DOWN) {
            viewModel.focusedEditor.stopSearch(); findOpen = false
            return@handler true
        }
        val command = WorkspaceCommand.forKey(event) ?: return@handler false
        runCommand(command)
        true
    }

    BoxWithConstraints(Modifier.fillMaxSize()) {
    // Tablets and landscape phones keep the explorer docked beside the editor.
    val wide = maxWidth >= 720.dp
    val toggleExplorer: () -> Unit = {
        if (wide) dockedExplorer = !dockedExplorer else scope.launch { if (drawerState.isOpen) drawerState.close() else drawerState.open() }
    }
    LaunchedEffect(toggleExplorerRequest) { if (toggleExplorerRequest > 0) toggleExplorer() }
    ModalNavigationDrawer(
        drawerState = drawerState,
        // The drawer's own gesture takes any horizontal drag anywhere, so scrolling code would
        // pull the explorer out. It only closes the drawer; opening by swipe, when turned on,
        // goes through explorerEdgeSwipe below, which wants a quick swipe from the edge.
        gesturesEnabled = !wide && drawerState.isOpen,
        drawerContent = {
            if (!wide) {
                ModalDrawerSheet(
                    modifier = Modifier.widthIn(max = 300.dp),
                    drawerContainerColor = MaterialTheme.colorScheme.surfaceContainerLow,
                    drawerShape = MaterialTheme.shapes.extraSmall,
                ) {
                    ExplorerPanel(
                        projectName = displayName,
                        state = state,
                        viewModel = viewModel,
                        onFileOpened = { scope.launch { drawerState.close() } },
                        modifier = Modifier.statusBarsPadding(),
                        onSearch = { projectSearchOpen = true; scope.launch { drawerState.close() } },
                    )
                }
            }
        },
    ) {
        Row(Modifier.fillMaxSize()) {
        if (wide && dockedExplorer) {
            Surface(color = MaterialTheme.colorScheme.surfaceContainerLow, modifier = Modifier.width(260.dp).fillMaxHeight()) {
                ExplorerPanel(
                    projectName = displayName,
                    state = state,
                    viewModel = viewModel,
                    onFileOpened = {},
                    modifier = Modifier.statusBarsPadding().navigationBarsPadding(),
                    onSearch = { projectSearchOpen = true },
                )
            }
            VerticalDivider(color = MaterialTheme.colorScheme.outlineVariant)
        }
        Box(
            Modifier.weight(1f).fillMaxHeight().background(MaterialTheme.colorScheme.background)
                .explorerEdgeSwipe(explorerSwipe.takeIf { !wide && settings.explorerSwipe && drawerState.isClosed }) {
                    scope.launch { drawerState.open() }
                },
        ) {
            Column(Modifier.fillMaxSize().navigationBarsPadding().imePadding()) {
                CompactTopBar(
                    title = displayName,
                    subtitle = state.activeFile?.let { File(it).name + if (it in state.dirtyFiles) " •" else "" },
                    navigation = {
                        ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), leave)
                        ToolbarIconButton(Icons.Filled.FolderOpen, stringResource(R.string.workspace_explorer), toggleExplorer, highlighted = wide && dockedExplorer)
                    },
                    actions = {
                        val accent = MaterialTheme.colorScheme.primary
                        UndoRedoButtons(focusedEditor, tint = accent)
                        if (state.readOnly) {
                            // Nothing to save in read-only mode: the lock says why, and the menu turns it off.
                            val refused = stringResource(R.string.read_only_refused)
                            ToolbarIconButton(Icons.Filled.Lock, stringResource(R.string.read_only_badge), { viewModel.showMessage(refused) }, tint = accent)
                        } else {
                            ToolbarIconButton(Icons.Filled.Save, stringResource(R.string.workspace_save_all), viewModel::saveAll, enabled = state.dirtyFiles.isNotEmpty())
                        }
                        if (state.buildStatus == BuildStatus.RUNNING) {
                            ToolbarIconButton(Icons.Filled.Stop, stringResource(R.string.workspace_cancel_build), viewModel::cancelBuild, tint = LocalDiagnosticColors.current.error)
                        } else {
                            ToolbarIconButton(Icons.Filled.Build, stringResource(R.string.workspace_build), { build(false) })
                            ToolbarIconButton(Icons.Filled.PlayArrow, stringResource(R.string.workspace_build_and_run), { build(true) }, tint = LocalDiagnosticColors.current.success)
                        }
                        Box {
                            ToolbarIconButton(Icons.Filled.MoreVert, stringResource(R.string.action_more), { menuOpen = true })
                            DropdownMenu(expanded = menuOpen, onDismissRequest = { menuOpen = false }) {
                                val item: @Composable (String, () -> Unit) -> Unit = { text, action ->
                                    MenuItem(text) { menuOpen = false; action() }
                                }
                                item(stringResource(R.string.workspace_menu_command_palette)) { paletteOpen = true }
                                item(stringResource(R.string.workspace_menu_go_to_file)) { quickOpen = true }
                                item(stringResource(R.string.workspace_menu_find_replace)) { replaceMode = true; findOpen = true }
                                item(stringResource(R.string.workspace_menu_search_project)) { projectSearchOpen = true }
                                item(stringResource(R.string.workspace_menu_format)) { viewModel.formatDocument() }
                                item(stringResource(R.string.workspace_menu_go_to_definition)) { viewModel.goToDefinition() }
                                item(stringResource(R.string.workspace_menu_rename_symbol)) { renameFrom = viewModel.focusedEditor.wordAtCaret() }
                                item(stringResource(R.string.workspace_menu_reanalyze)) { viewModel.reanalyzeProject() }
                                item(if (state.splitOpen) stringResource(R.string.workspace_close_split) else stringResource(R.string.workspace_menu_split)) { viewModel.toggleSplit() }
                                item(stringResource(R.string.workspace_menu_libraries)) { viewModel.refreshConfig { librariesOpen = true } }
                                item(stringResource(R.string.workspace_menu_build_settings)) { viewModel.refreshConfig { buildSettingsOpen = true } }
                                CheckMenuItem(stringResource(R.string.workspace_menu_read_only), checked = state.readOnly) {
                                    menuOpen = false
                                    viewModel.setReadOnly(!state.readOnly)
                                }
                                if (isCMake) {
                                    item(stringResource(R.string.workspace_menu_choose_program)) { chooseProgram() }
                                    item(stringResource(R.string.workspace_menu_run_tests)) { runTests() }
                                }
                                item(stringResource(R.string.workspace_new_file)) { newFileDialog = true }
                                item(if (state.panelVisible) stringResource(R.string.workspace_menu_hide_output) else stringResource(R.string.workspace_menu_show_output)) { viewModel.togglePanel() }
                                item(stringResource(R.string.workspace_menu_program_log)) { viewModel.showProgramLog { ProgramRunner.readProgramLog() } }
                                item(stringResource(R.string.common_terminal)) { ProgramRunner.openShell(context, container) }
                                item(stringResource(R.string.common_packages)) { onOpenPackages() }
                                item(stringResource(R.string.workspace_menu_export)) { viewModel.saveAll(); onExport() }
                                item(stringResource(R.string.settings_title)) { onOpenSettings() }
                            }
                        }
                    },
                )
                if (state.openFiles.isNotEmpty()) {
                    EditorTabs(
                        openFiles = state.openFiles,
                        activeFile = state.activeFile,
                        dirtyFiles = state.dirtyFiles,
                        onSelect = { viewModel.openFile(File(it)) },
                        onClose = viewModel::closeFile,
                    )
                }
                if (findOpen) FindReplaceBar(focusedEditor, onClose = { findOpen = false }, startWithReplace = replaceMode)
                Row(Modifier.weight(1f).fillMaxWidth()) {
                    CodeEditor(
                        controller = viewModel.editor,
                        preferences = settings.editor,
                        onFontSizeChange = saveEditorFontSize,
                        modifier = Modifier.weight(1f).fillMaxHeight(),
                    )
                    if (state.splitOpen) {
                        VerticalDivider(color = if (state.splitFocused) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outlineVariant)
                        Column(Modifier.weight(1f).fillMaxHeight()) {
                            SplitHeader(
                                file = state.splitFile,
                                dirty = state.splitFile in state.dirtyFiles,
                                focused = state.splitFocused,
                                onClose = viewModel::toggleSplit,
                            )
                            CodeEditor(
                                controller = viewModel.splitEditor,
                                preferences = settings.editor,
                                onFontSizeChange = saveEditorFontSize,
                                modifier = Modifier.weight(1f).fillMaxWidth(),
                            )
                        }
                    }
                }
                ParameterHintsBar(viewModel.signatureHelp, onDismiss = viewModel::dismissParameterHints)
                if (settings.showEditorToolbar || settings.showSymbolRow && !state.readOnly) {
                    EditorAccessoryBar(
                        focusedEditor,
                        onFind = { replaceMode = false; findOpen = true },
                        showActions = settings.showEditorToolbar,
                        // The symbol keys only type, which a read-only editor refuses.
                        showSymbols = settings.showSymbolRow && !state.readOnly,
                        codeActions = CodeActions(
                            onDefinition = viewModel::goToDefinition,
                            onRename = { renameFrom = viewModel.focusedEditor.wordAtCaret() },
                            onFormat = { viewModel.formatDocument() },
                            onReferences = if (settings.findReferences) viewModel::findReferences else null,
                            onParameterHints = if (settings.parameterHints) viewModel::showParameterHints else null,
                        ),
                        showCompletionButton = settings.completionButton,
                    )
                }
                if (state.panelVisible) {
                    BuildPanel(
                        log = viewModel.log,
                        diagnostics = state.diagnostics,
                        onDiagnosticClick = viewModel::openDiagnostic,
                        onClose = viewModel::hidePanel,
                        onMessage = viewModel::showMessage,
                        onResize = { deltaPx ->
                            panelHeight = (panelHeight - deltaPx / density.density).coerceIn(0f, maxPanelHeight)
                        },
                        onResizeEnd = {
                            if (panelHeight < PANEL_CLOSE_HEIGHT_DP) {
                                // Dragged (almost) shut: close it, and reopen at the last good height.
                                panelHeight = panelRestoreHeight
                                viewModel.hidePanel()
                            } else {
                                panelRestoreHeight = panelHeight
                            }
                        },
                        modifier = Modifier.fillMaxWidth().height(panelHeight.coerceAtMost(maxPanelHeight).dp),
                    )
                }
                StatusBar(
                    state = state,
                    editor = focusedEditor,
                    tabWidth = settings.editor.tabWidth,
                    onTogglePanel = viewModel::togglePanel,
                )
            }
            NfSnackbarHost(snackbar, Modifier.align(Alignment.BottomCenter).navigationBarsPadding().padding(bottom = 24.dp))
        }
        }
    }
    }

    state.assetFile?.let { file -> AssetViewerDialog(file, onDismiss = viewModel::closeAssetViewer) }

    state.hoverText?.let { text -> HoverDialog(text, onDismiss = viewModel::dismissHover) }

    state.references?.let { references ->
        ReferencesDialog(
            references = references,
            onOpen = { file, match -> viewModel.dismissReferences(); viewModel.openSearchMatch(file, match) },
            onDismiss = viewModel::dismissReferences,
        )
    }

    trustRequest?.let { action ->
        val project = state.project
        if (project == null) {
            trustRequest = null
        } else {
            TrustProjectDialog(
                project = project,
                onTrust = {
                    trustRequest = null
                    container.projectTrust.trust(project.root)
                    action()
                },
                onDismiss = { trustRequest = null },
            )
        }
    }

    renameFrom?.let { current ->
        RenameDialog(current, onRename = { name -> renameFrom = null; viewModel.rename(name) }, onDismiss = { renameFrom = null })
    }

    if (projectSearchOpen) {
        val searchState by viewModel.search.collectAsStateWithLifecycle()
        ProjectSearchDialog(
            state = searchState,
            onSearch = viewModel::searchInProject,
            onReplacementChange = viewModel::setSearchReplacement,
            onReplaceAll = viewModel::replaceInProject,
            onOpen = { file, match -> projectSearchOpen = false; viewModel.openSearchMatch(file, match) },
            onDismiss = { projectSearchOpen = false },
        )
    }

    if (goToLineOpen) {
        val lineCount = remember { viewModel.focusedEditor.document?.text()?.count { it == '\n' }?.plus(1) ?: 1 }
        GoToLineDialog(
            lineCount = lineCount,
            onGo = { line, column -> goToLineOpen = false; viewModel.focusedEditor.goTo(line, column); viewModel.focusedEditor.focus() },
            onDismiss = { goToLineOpen = false },
        )
    }

    if (paletteOpen) {
        val items = remember { WorkspaceCommand.entries.filter { it != WorkspaceCommand.COMMAND_PALETTE }.map { PickerItem(it, context.getString(it.titleRes), it.shortcutLabel) } }
        PickerDialog(
            title = stringResource(R.string.workspace_commands_title),
            placeholder = stringResource(R.string.workspace_commands_placeholder),
            items = items,
            onPick = { command -> paletteOpen = false; runCommand(command) },
            onDismiss = { paletteOpen = false },
        )
    }

    if (quickOpen) {
        // The explorer only lists open folders; "Go to file" walks the whole project once per opening.
        val items by produceState(emptyList<PickerItem<File>>()) {
            value = viewModel.allFiles().map { PickerItem(it.file, it.relativePath, "") }
        }
        PickerDialog(
            title = stringResource(R.string.workspace_go_to_file_title),
            placeholder = stringResource(R.string.workspace_go_to_file_placeholder),
            items = items,
            onPick = { file -> quickOpen = false; viewModel.openFile(file) },
            onDismiss = { quickOpen = false },
        )
    }

    if (buildSettingsOpen) {
        state.project?.let { project ->
            BuildSettingsDialog(project, onSave = viewModel::updateConfig, onDismiss = { buildSettingsOpen = false })
        }
    }

    if (runTargetOpen) {
        state.project?.let { project ->
            // Read once per opening: the reply changes only when the project is configured again.
            var loading by remember { mutableStateOf(true) }
            val programs by produceState<List<CMakeProgram>?>(initialValue = null, project.root) {
                value = viewModel.cmakePrograms()
                loading = false
            }
            RunTargetDialog(
                projectName = project.name,
                programs = programs,
                loading = loading,
                current = project.config.runTarget,
                buildDir = ProgramTargets.buildDirectory(project, BuildType.DEBUG),
                onPick = viewModel::setRunTarget,
                onRunTests = runTests,
                onDismiss = { runTargetOpen = false },
            )
        }
    }

    state.diff?.let { diff ->
        DiffDialog(
            diff = diff,
            onOpen = {
                viewModel.closeDiff()
                state.project?.let { viewModel.openFile(File(it.root, diff.path)) }
            },
            onDiscard = { viewModel.discard(diff.path) },
            onDismiss = viewModel::closeDiff,
        )
    }

    GitDialogs(state, viewModel)

    if (librariesOpen) {
        state.project?.let { project ->
            LibrariesDialog(project.config, viewModel, onDismiss = { librariesOpen = false })
        }
    }

    if (newFileDialog) {
        var name by rememberSaveable { mutableStateOf("src/") }
        NfDialog(
            title = stringResource(R.string.workspace_new_file),
            onDismiss = { newFileDialog = false },
            maxWidth = 440.dp,
            actions = {
                DialogSecondaryButton(stringResource(R.string.action_cancel)) { newFileDialog = false }
                DialogPrimaryButton(stringResource(R.string.action_create), onClick = { newFileDialog = false; viewModel.createFile(name) }, enabled = name.isNotBlank())
            },
        ) {
            NfTextField(
                value = name,
                onValueChange = { name = it },
                label = stringResource(R.string.workspace_new_file_path),
                placeholder = "src/player.cpp",
                supportingText = stringResource(R.string.workspace_new_file_hint),
                monospace = true,
                modifier = Modifier.padding(14.dp),
            )
        }
    }
}

/** Title row of the split editor. */
@Composable
private fun SplitHeader(file: String?, dirty: Boolean, focused: Boolean, onClose: () -> Unit) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainerLow) {
        Row(Modifier.fillMaxWidth().height(28.dp).padding(start = 10.dp), verticalAlignment = Alignment.CenterVertically) {
            Text(
                (file?.let { File(it).name } ?: stringResource(R.string.workspace_split_empty)) + if (dirty) " ●" else "",
                style = MaterialTheme.typography.labelMedium,
                color = if (focused) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            Box(Modifier.size(28.dp).clickable(onClick = onClose), contentAlignment = Alignment.Center) {
                Icon(Icons.Filled.Close, contentDescription = stringResource(R.string.workspace_close_split), modifier = Modifier.size(14.dp))
            }
        }
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

@Composable
private fun MenuItem(text: String, onClick: () -> Unit) {
    DropdownMenuItem(
        text = { Text(text, style = MaterialTheme.typography.bodyMedium) },
        onClick = onClick,
        modifier = Modifier.height(36.dp),
    )
}

/** A menu entry with a check mark at the end while [checked]. */
@Composable
private fun CheckMenuItem(text: String, checked: Boolean, onClick: () -> Unit) {
    DropdownMenuItem(
        text = { Text(text, style = MaterialTheme.typography.bodyMedium) },
        trailingIcon = if (checked) {
            { Icon(Icons.Filled.Check, contentDescription = null, modifier = Modifier.size(18.dp)) }
        } else {
            null
        },
        onClick = onClick,
        modifier = Modifier.height(36.dp),
    )
}

/** Slim editor tabs (32dp) with a close button and an accent line under the active tab. */
@Composable
private fun EditorTabs(
    openFiles: List<String>,
    activeFile: String?,
    dirtyFiles: Set<String>,
    onSelect: (String) -> Unit,
    onClose: (String) -> Unit,
) {
    Surface(color = MaterialTheme.colorScheme.surfaceContainerLow) {
        Row(Modifier.fillMaxWidth().height(32.dp).horizontalScroll(rememberScrollState())) {
            openFiles.forEach { path ->
                val active = path == activeFile
                Column(
                    Modifier
                        .fillMaxHeight()
                        .background(if (active) MaterialTheme.colorScheme.background else Color.Transparent)
                        .clickable { onSelect(path) },
                ) {
                    Row(Modifier.weight(1f).padding(start = 10.dp, end = 2.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            File(path).name,
                            style = MaterialTheme.typography.labelMedium,
                            color = if (active) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.onSurfaceVariant,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        if (path in dirtyFiles) {
                            Text(" ●", style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.primary)
                        }
                        Box(Modifier.size(26.dp).clickable { onClose(path) }, contentAlignment = Alignment.Center) {
                            Icon(Icons.Filled.Close, contentDescription = stringResource(R.string.workspace_close_tab, File(path).name), modifier = Modifier.size(14.dp))
                        }
                    }
                    Box(
                        Modifier.fillMaxWidth().height(2.dp)
                            .background(if (active) MaterialTheme.colorScheme.primary else Color.Transparent),
                    )
                }
            }
        }
    }
    HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
}

/** VS Code-style status bar: build state and problem counts on the left, caret and file info on the right. */
@Composable
private fun StatusBar(state: WorkspaceUiState, editor: CodeEditorController, tabWidth: Int, onTogglePanel: () -> Unit) {
    val diagnostics = LocalDiagnosticColors.current
    // Live clangd results for the open file when available, otherwise the last build's.
    val live = state.intelStatus == IntelStatus.Ready
    val errors = if (live) state.liveErrors else state.diagnostics.count { it.severity == Severity.ERROR }
    val warnings = if (live) state.liveWarnings else state.diagnostics.count { it.severity == Severity.WARNING }
    val background = when (state.buildStatus) {
        BuildStatus.FAILED -> diagnostics.error.copy(alpha = 0.25f)
        else -> MaterialTheme.colorScheme.primaryContainer
    }
    Surface(color = background, contentColor = MaterialTheme.colorScheme.onPrimaryContainer) {
        Row(
            Modifier.fillMaxWidth().height(24.dp).clickable(onClick = onTogglePanel).padding(horizontal = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            state.git?.let { git ->
                StatusText("⎇ ${git.branch ?: "main"}" + if (git.hasChanges) "*" else "")
                Spacer(Modifier.width(10.dp))
            }
            when (state.buildStatus) {
                BuildStatus.RUNNING -> {
                    CircularProgressIndicator(Modifier.size(11.dp), strokeWidth = 1.5.dp)
                    StatusText(" " + stringResource(R.string.workspace_status_building))
                }
                BuildStatus.SUCCEEDED -> StatusText("✓ " + stringResource(R.string.workspace_status_succeeded))
                BuildStatus.FAILED -> StatusText("✗ " + stringResource(R.string.build_log_failed))
                BuildStatus.IDLE -> StatusText(stringResource(R.string.workspace_status_ready))
            }
            Spacer(Modifier.width(12.dp))
            Icon(Icons.Filled.Error, contentDescription = stringResource(R.string.workspace_errors), modifier = Modifier.size(12.dp))
            StatusText(" $errors  ")
            Icon(Icons.Filled.Warning, contentDescription = stringResource(R.string.workspace_warnings), modifier = Modifier.size(12.dp))
            StatusText(" $warnings")
            Spacer(Modifier.width(12.dp))
            StatusText(
                when (val intel = state.intelStatus) {
                    IntelStatus.Ready -> "clangd ✓"
                    IntelStatus.Starting -> "clangd…"
                    is IntelStatus.Unavailable -> "clangd ✗"
                    IntelStatus.Off -> ""
                },
            )
            Spacer(Modifier.weight(1f))
            CaretPosition(editor)
            Spacer(Modifier.width(12.dp))
            IndentationLabel(editor, tabWidth)
            Spacer(Modifier.width(12.dp))
            StatusText(languageOf(state.activeFile))
        }
    }
}

/** Undo and redo for [editor]; reads the editor's state here so a key press recomposes only these. */
@Composable
private fun UndoRedoButtons(editor: CodeEditorController, tint: Color) {
    val editorState by editor.state.collectAsStateWithLifecycle()
    ToolbarIconButton(Icons.AutoMirrored.Filled.Undo, stringResource(R.string.workspace_undo), editor::undo, enabled = editorState.canUndo, tint = tint)
    ToolbarIconButton(Icons.AutoMirrored.Filled.Redo, stringResource(R.string.workspace_redo), editor::redo, enabled = editorState.canRedo, tint = tint)
}

/** "Ln 12, Col 4" of [editor]: the caret moves with every key, so only this text follows it. */
@Composable
private fun CaretPosition(editor: CodeEditorController) {
    val editorState by editor.state.collectAsStateWithLifecycle()
    StatusText(stringResource(R.string.workspace_status_position, editorState.line, editorState.column))
}

/** Reads the editor's state here, like [CaretPosition], so that opening a file recomposes only this. */
@Composable
private fun IndentationLabel(editor: CodeEditorController, tabWidth: Int) {
    val editorState by editor.state.collectAsStateWithLifecycle()
    StatusText(stringResource(if (editorState.usesTabs) R.string.workspace_status_tabs else R.string.workspace_status_spaces, tabWidth))
}

@Composable
private fun StatusText(text: String) {
    Text(text, style = MaterialTheme.typography.labelSmall, maxLines = 1)
}

@Composable
private fun languageOf(path: String?): String {
    val name = path?.substringAfterLast('/') ?: return ""
    if (name == "CMakeLists.txt") return "CMake"
    return when (name.substringAfterLast('.', "").lowercase()) {
        "c" -> "C"
        "h" -> stringResource(R.string.workspace_language_c_header)
        "cpp", "cc", "cxx", "c++" -> "C++"
        "hpp", "hh", "hxx", "inl" -> stringResource(R.string.workspace_language_cpp_header)
        "cmake" -> "CMake"
        "json" -> "JSON"
        "md" -> "Markdown"
        else -> stringResource(R.string.workspace_language_plain)
    }
}

private const val PANEL_DEFAULT_HEIGHT_DP = 200f

/** Releasing a drag with the output panel shorter than this closes it. */
private const val PANEL_CLOSE_HEIGHT_DP = 56f
