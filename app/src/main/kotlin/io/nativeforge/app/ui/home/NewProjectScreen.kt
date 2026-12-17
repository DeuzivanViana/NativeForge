package io.nativeforge.app.ui.home

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Add
import androidx.compose.material.icons.filled.Android
import androidx.compose.material.icons.filled.Apps
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.Bolt
import androidx.compose.material.icons.filled.Brush
import androidx.compose.material.icons.filled.Calculate
import androidx.compose.material.icons.filled.Category
import androidx.compose.material.icons.filled.CheckCircle
import androidx.compose.material.icons.filled.Checklist
import androidx.compose.material.icons.filled.Code
import androidx.compose.material.icons.filled.Contacts
import androidx.compose.material.icons.filled.Dashboard
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.FormatPaint
import androidx.compose.material.icons.filled.Gradient
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Inventory2
import androidx.compose.material.icons.filled.Layers
import androidx.compose.material.icons.filled.Nfc
import androidx.compose.material.icons.filled.Palette
import androidx.compose.material.icons.filled.PhoneAndroid
import androidx.compose.material.icons.filled.Piano
import androidx.compose.material.icons.filled.Save
import androidx.compose.material.icons.filled.Science
import androidx.compose.material.icons.filled.Speed
import androidx.compose.material.icons.filled.SportsBasketball
import androidx.compose.material.icons.filled.SportsEsports
import androidx.compose.material.icons.filled.Storage
import androidx.compose.material.icons.filled.Terminal
import androidx.compose.material.icons.filled.Terrain
import androidx.compose.material.icons.filled.VideogameAsset
import androidx.compose.material.icons.filled.ViewInAr
import androidx.compose.material.icons.filled.Widgets
import androidx.compose.material.icons.filled._3dRotation
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.project.ProjectNameValidator
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.ProjectAppearance
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.project.template.TemplateCategory
import io.nativeforge.core.ui.component.BottomActionBar
import io.nativeforge.core.ui.component.ChoiceCard
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.FormSection
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.PrimaryActionButton
import io.nativeforge.core.ui.component.SegmentedChoice
import io.nativeforge.core.ui.component.Tag
import io.nativeforge.core.ui.component.ToolbarIconButton
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import java.io.File

/** Width from which the screen shows templates and options side by side (tablets, foldables, landscape). */
private val TwoPaneWidth = 840.dp

/** Pause in typing before the name is checked against the chosen folder of the device. */
private const val NAME_CHECK_DELAY_MS = 150L

/**
 * "New project", full screen in the style of Export: name and location, a filterable gallery of
 * templates, the options the chosen template supports, and a bottom bar with a summary and the
 * Create button. [location] is a folder of the device chosen through [onChooseLocation], or null
 * for NativeForge's own storage.
 */
@Composable
fun NewProjectScreen(
    existingNames: Set<String>,
    location: File?,
    onChooseLocation: () -> Unit,
    onResetLocation: () -> Unit,
    onBack: () -> Unit,
    onCreate: (String, ProjectTemplate, ProjectOptions, File?) -> Unit,
    /** Where disk checks and the template preview run: never on the main thread. */
    io: CoroutineDispatcher = Dispatchers.IO,
) {
    BackHandler(onBack = onBack)

    var templateId by rememberSaveable { mutableStateOf(ProjectTemplates.all.first().id) }
    val template = ProjectTemplates.byId(templateId) ?: ProjectTemplates.all.first()
    var languageName by rememberSaveable(templateId) { mutableStateOf(template.languages.first().name) }
    val language = Language.valueOf(languageName)
    var standard by rememberSaveable(templateId, languageName) { mutableStateOf(language.defaultStandard) }
    var buildSystemName by rememberSaveable(templateId) { mutableStateOf(template.buildSystems.first().name) }
    var orientationName by rememberSaveable { mutableStateOf(ExportSettings.Orientation.UNSPECIFIED.name) }
    // Icon and colour in the project list, chosen in a dialog; automatic until the user picks.
    var appearanceIcon by rememberSaveable { mutableStateOf(ProjectAppearance.AUTO) }
    var appearanceColor by rememberSaveable { mutableStateOf(ProjectAppearance.AUTO) }
    var editingAppearance by rememberSaveable { mutableStateOf(false) }
    val appearance = ProjectAppearance(icon = appearanceIcon, color = appearanceColor)

    // Until the user types a name, the project is named after the template ("my_raylib"), so
    // picking a template and pressing Create is enough.
    var typedName by rememberSaveable { mutableStateOf("") }
    var nameTyped by rememberSaveable { mutableStateOf(false) }
    // Names in NativeForge's storage are checked against the list in memory. In a folder of the
    // device they are checked on disk, which is a call into shared storage that now and then
    // takes long: off the main thread, so typing or deleting the name never waits for it.
    val workspaceSuggestion = remember(templateId, existingNames) { ProjectNameValidator.suggest(templateId) { it in existingNames } }
    val folderSuggestion by produceState<String?>(null, templateId, location) {
        value = location?.let { parent -> withContext(io) { ProjectNameValidator.suggest(templateId) { File(parent, it).exists() } } }
    }
    val suggestion = if (location == null) workspaceSuggestion else folderSuggestion ?: workspaceSuggestion
    val name = if (nameTyped) typedName else suggestion
    val trimmed = name.trim()
    // The folder the check last answered for, and whether it exists. Creating stays possible
    // while a check runs: the repository refuses an existing folder anyway.
    val target = location?.let { File(it, trimmed) }
    val folderCheck by produceState<Pair<File, Boolean>?>(null, target) {
        if (target == null || trimmed.isEmpty()) return@produceState
        delay(NAME_CHECK_DELAY_MS)
        value = target to withContext(io) { target.exists() }
    }
    val folderExists = target != null && folderCheck?.let { (checked, exists) -> checked == target && exists } == true
    val nameError = when {
        trimmed.isEmpty() -> if (nameTyped) stringResource(R.string.new_project_error_empty_name) else null
        location == null && trimmed in existingNames -> stringResource(R.string.new_project_error_exists)
        folderExists -> stringResource(R.string.new_project_error_folder_exists, trimmed)
        else -> ProjectNameValidator.validate(trimmed)
    }

    val options = ProjectOptions(
        language = language,
        standard = standard,
        buildSystem = BuildSystemKind.valueOf(buildSystemName),
        orientation = ExportSettings.Orientation.valueOf(orientationName),
        appearance = appearance,
    )
    // Generating a template reads its sources from the APK: in the background, only for the names.
    val files by produceState(emptyList<String>(), template, options) {
        value = withContext(io) { template.generate(trimmed.ifEmpty { "project" }, options).files.keys.sorted() }
    }
    val canCreate = trimmed.isNotEmpty() && nameError == null

    Column(
        Modifier
            .fillMaxSize()
            .background(MaterialTheme.colorScheme.background)
            // Drawn over the home screen: taps on empty space must not reach the list below.
            .pointerInput(Unit) { awaitPointerEventScope { while (true) awaitPointerEvent() } }
            // The bottom bar rides above the keyboard while the name is typed.
            .imePadding(),
    ) {
        CompactTopBar(
            title = stringResource(R.string.home_new_project),
            subtitle = stringResource(R.string.new_project_subtitle),
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
        )

        val projectSection: @Composable () -> Unit = {
            ProjectSection(
                name = name,
                onNameChange = { typedName = it; nameTyped = true },
                nameError = nameError,
                location = location,
                onChooseLocation = onChooseLocation,
                onResetLocation = onResetLocation,
                appearance = appearance,
                runtime = template.runtime,
                onEditAppearance = { editingAppearance = true },
            )
        }
        val templateSection: @Composable () -> Unit = {
            TemplateGallery(selectedId = templateId, onSelect = { templateId = it.id })
        }
        val optionSections: @Composable () -> Unit = {
            TemplateDetails(template, files)
            BuildOptions(
                template = template,
                language = language,
                onLanguage = { languageName = it.name },
                standard = standard,
                onStandard = { standard = it },
                buildSystem = BuildSystemKind.valueOf(buildSystemName),
                onBuildSystem = { buildSystemName = it.name },
            )
            if (template.runtime.producesSharedLibrary) {
                DisplayOptions(
                    orientation = ExportSettings.Orientation.valueOf(orientationName),
                    onOrientation = { orientationName = it.name },
                )
            }
        }

        BoxWithConstraints(Modifier.fillMaxWidth().weight(1f)) {
            if (maxWidth >= TwoPaneWidth) {
                Row(Modifier.fillMaxSize()) {
                    FormColumn(Modifier.weight(1.4f)) { projectSection(); templateSection() }
                    FormColumn(Modifier.weight(1f)) { optionSections() }
                }
            } else {
                FormColumn(Modifier.fillMaxWidth()) {
                    projectSection()
                    templateSection()
                    optionSections()
                }
            }
        }

        BottomActionBar {
            val create: @Composable (Modifier) -> Unit = { modifier ->
                PrimaryActionButton(
                    text = stringResource(R.string.new_project_create),
                    icon = Icons.Filled.Add,
                    enabled = canCreate,
                    onClick = { onCreate(trimmed, template, options, location) },
                    modifier = modifier,
                )
            }
            BoxWithConstraints {
                if (maxWidth >= TwoPaneWidth) {
                    // Wide screens: summary and button side by side instead of a 2000px button.
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                        Box(Modifier.weight(1f)) { CreateSummary(template, trimmed, options, location, nameError) }
                        create(Modifier.width(320.dp))
                    }
                } else {
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        CreateSummary(template, trimmed, options, location, nameError)
                        create(Modifier)
                    }
                }
            }
        }
    }
    if (editingAppearance) {
        ProjectAppearanceDialog(
            name = trimmed.ifEmpty { suggestion },
            runtime = template.runtime,
            initial = appearance,
            onDismiss = { editingAppearance = false },
            onConfirm = {
                appearanceIcon = it.icon
                appearanceColor = it.color
                editingAppearance = false
            },
        )
    }
}

@Composable
private fun FormColumn(modifier: Modifier, content: @Composable () -> Unit) {
    Column(
        modifier.fillMaxHeight().verticalScroll(rememberScrollState()).padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) { content() }
}

@Composable
private fun ProjectSection(
    name: String,
    onNameChange: (String) -> Unit,
    nameError: String?,
    location: File?,
    onChooseLocation: () -> Unit,
    onResetLocation: () -> Unit,
    appearance: ProjectAppearance,
    runtime: RuntimeKind,
    onEditAppearance: () -> Unit,
) {
    FormSection(stringResource(R.string.new_project_section_project)) {
        NfTextField(
            value = name,
            onValueChange = onNameChange,
            label = stringResource(R.string.new_project_name),
            placeholder = "my_game",
            error = nameError,
            supportingText = stringResource(R.string.new_project_name_hint),
        )
        AppearanceRow(appearance, runtime, name.trim().ifEmpty { "project" }, onEditAppearance)
        Column {
            FieldLabel(stringResource(R.string.new_project_location))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.height(IntrinsicSize.Min)) {
                ChoiceCard(
                    icon = Icons.Filled.Inventory2,
                    title = "NativeForge",
                    subtitle = stringResource(R.string.new_project_location_app_summary),
                    selected = location == null,
                    onClick = onResetLocation,
                    modifier = Modifier.weight(1f).fillMaxHeight(),
                )
                ChoiceCard(
                    icon = Icons.Filled.FolderOpen,
                    title = stringResource(R.string.new_project_location_phone),
                    subtitle = location?.path ?: stringResource(R.string.new_project_location_phone_summary),
                    selected = location != null,
                    onClick = onChooseLocation,
                    modifier = Modifier.weight(1f).fillMaxHeight(),
                )
            }
            if (location != null) {
                TextButton(onClick = onChooseLocation, modifier = Modifier.align(Alignment.End)) { Text(stringResource(R.string.new_project_change_folder)) }
            }
        }
    }
}

/** The project's badge as it will look in the list, with a button to change it. */
@Composable
private fun AppearanceRow(appearance: ProjectAppearance, runtime: RuntimeKind, name: String, onEdit: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    Column {
        FieldLabel(stringResource(R.string.project_appearance_title))
        Surface(
            shape = MaterialTheme.shapes.small,
            color = colors.surfaceContainerLow,
            border = BorderStroke(1.dp, colors.outlineVariant),
            modifier = Modifier.fillMaxWidth().clickable(onClickLabel = stringResource(R.string.new_project_appearance_change), onClick = onEdit),
        ) {
            Row(Modifier.padding(horizontal = 10.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                ProjectBadge(appearance, runtime, name)
                Spacer(Modifier.width(10.dp))
                Text(
                    if (appearance.isAutomatic) stringResource(R.string.project_appearance_automatic) else stringResource(R.string.new_project_appearance_custom),
                    style = MaterialTheme.typography.bodySmall,
                    modifier = Modifier.weight(1f),
                )
                TextButton(onClick = onEdit) { Text(stringResource(R.string.new_project_appearance_change)) }
            }
        }
    }
}

/** Every template as cards, filtered by category and by a search box. */
@Composable
private fun TemplateGallery(selectedId: String, onSelect: (ProjectTemplate) -> Unit) {
    var categoryName by rememberSaveable { mutableStateOf<String?>(null) }
    var query by rememberSaveable { mutableStateOf("") }
    val category = categoryName?.let(TemplateCategory::valueOf)
    val shown = remember(category, query) { ProjectTemplates.search(query, category) }

    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            stringResource(R.string.new_project_template_header),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            modifier = Modifier.padding(start = 2.dp),
        )
        val categories = listOf<TemplateCategory?>(null) + TemplateCategory.entries
        SegmentedChoice(
            options = categories,
            selected = category,
            onSelect = { categoryName = it?.name },
            label = { item ->
                when (item) {
                    null -> stringResource(R.string.new_project_category_all)
                    TemplateCategory.EXAMPLE -> stringResource(R.string.new_project_category_examples)
                    else -> item.displayName
                }
            },
            modifier = Modifier.fillMaxWidth(),
        )
        NfTextField(
            value = query,
            onValueChange = { query = it },
            placeholder = stringResource(R.string.new_project_search_placeholder),
        )
        BoxWithConstraints(Modifier.fillMaxWidth()) {
            val columns = (maxWidth / 180.dp).toInt().coerceIn(2, 4)
            Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
                if (shown.isEmpty()) {
                    Hint(stringResource(R.string.new_project_no_match, query.trim()))
                }
                TemplateCategory.entries.forEach { group ->
                    val templates = shown.filter { it.category == group }
                    if (templates.isEmpty()) return@forEach
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        FieldLabel("${group.displayName} · ${templates.size}")
                        if (group == TemplateCategory.EXAMPLE) {
                            Hint(stringResource(R.string.new_project_examples_hint))
                            CardGrid(templates, columns = if (columns >= 3) 2 else 1) { item, modifier ->
                                ExampleCard(item, selected = item.id == selectedId, modifier = modifier) { onSelect(item) }
                            }
                        } else {
                            CardGrid(templates, columns) { item, modifier ->
                                TemplateCard(item, selected = item.id == selectedId, modifier = modifier) { onSelect(item) }
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun CardGrid(
    templates: List<ProjectTemplate>,
    columns: Int,
    card: @Composable (ProjectTemplate, Modifier) -> Unit,
) {
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        templates.chunked(columns).forEach { row ->
            Row(Modifier.fillMaxWidth().height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                row.forEach { item -> card(item, Modifier.weight(1f).fillMaxHeight()) }
                repeat(columns - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}

@Composable
private fun TemplateCard(template: ProjectTemplate, selected: Boolean, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    Surface(
        onClick = onClick,
        shape = MaterialTheme.shapes.large,
        color = if (selected) colors.primary.copy(alpha = 0.10f) else colors.surfaceContainerLow,
        border = BorderStroke(if (selected) 2.dp else 1.dp, if (selected) colors.primary else colors.outlineVariant),
        modifier = modifier.heightIn(min = 92.dp).semantics { this.selected = selected },
    ) {
        Column(Modifier.padding(10.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(templateIcon(template), contentDescription = null, tint = if (selected) colors.primary else colors.onSurfaceVariant, modifier = Modifier.size(20.dp))
                Spacer(Modifier.width(8.dp))
                Text(
                    template.displayName,
                    style = MaterialTheme.typography.titleSmall,
                    color = if (selected) colors.primary else colors.onSurface,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                if (selected) Icon(Icons.Filled.CheckCircle, contentDescription = null, tint = colors.primary, modifier = Modifier.size(16.dp))
            }
            Text(
                template.description,
                style = MaterialTheme.typography.labelSmall,
                color = colors.onSurfaceVariant,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
            Spacer(Modifier.weight(1f))
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                template.languages.forEach { Tag(languageLabel(it), color = colors.secondary) }
            }
        }
    }
}

/** Wider card for an example project: description and the libraries it combines. */
@Composable
private fun ExampleCard(template: ProjectTemplate, selected: Boolean, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val colors = MaterialTheme.colorScheme
    Surface(
        onClick = onClick,
        shape = MaterialTheme.shapes.large,
        color = if (selected) colors.primary.copy(alpha = 0.10f) else colors.surfaceContainerLow,
        border = BorderStroke(if (selected) 2.dp else 1.dp, if (selected) colors.primary else colors.outlineVariant),
        modifier = modifier.semantics { this.selected = selected },
    ) {
        Row(Modifier.padding(10.dp), verticalAlignment = Alignment.CenterVertically) {
            TemplateBadge(template, size = 40)
            Spacer(Modifier.width(10.dp))
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        template.displayName,
                        style = MaterialTheme.typography.titleSmall,
                        color = if (selected) colors.primary else colors.onSurface,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f),
                    )
                    if (selected) Icon(Icons.Filled.CheckCircle, contentDescription = null, tint = colors.primary, modifier = Modifier.size(16.dp))
                }
                Text(template.description, style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant, maxLines = 2, overflow = TextOverflow.Ellipsis)
                Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    (template.requiredPackages + template.downloadedPackages).take(4).forEach { Tag(it, color = colors.tertiary) }
                }
            }
        }
    }
}

/** The template's icon on a tinted square. */
@Composable
private fun TemplateBadge(template: ProjectTemplate, size: Int) {
    val colors = MaterialTheme.colorScheme
    Surface(shape = MaterialTheme.shapes.small, color = colors.primary.copy(alpha = 0.15f), modifier = Modifier.size(size.dp)) {
        Box(contentAlignment = Alignment.Center) {
            Icon(templateIcon(template), contentDescription = null, tint = colors.primary, modifier = Modifier.size((size * 0.55f).dp))
        }
    }
}

@Composable
private fun TemplateDetails(template: ProjectTemplate, files: List<String>) {
    FormSection(template.displayName) {
        Text(template.details, style = MaterialTheme.typography.bodySmall)
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            DetailLine(stringResource(R.string.new_project_detail_runs), runsIn(template.runtime))
            DetailLine(
                stringResource(R.string.new_project_detail_libraries),
                template.requiredPackages.joinToString().ifEmpty { stringResource(R.string.common_none) } +
                    if (template.requiredPackages.isNotEmpty()) stringResource(R.string.new_project_libraries_bundled_suffix) else "",
            )
            if (template.downloadedPackages.isNotEmpty()) {
                DetailLine(
                    stringResource(R.string.new_project_detail_downloads),
                    template.downloadedPackages.joinToString() + stringResource(R.string.new_project_downloads_suffix),
                )
            }
            DetailLine(stringResource(R.string.new_project_detail_files), files.joinToString())
        }
    }
}

@Composable
private fun BuildOptions(
    template: ProjectTemplate,
    language: Language,
    onLanguage: (Language) -> Unit,
    standard: String,
    onStandard: (String) -> Unit,
    buildSystem: BuildSystemKind,
    onBuildSystem: (BuildSystemKind) -> Unit,
) {
    FormSection(stringResource(R.string.new_project_section_build)) {
        Column {
            FieldLabel(stringResource(R.string.new_project_language))
            SegmentedChoice(
                options = listOf(Language.C, Language.CPP),
                selected = language,
                onSelect = onLanguage,
                label = { languageLabel(it) },
                enabled = { it in template.languages },
                modifier = Modifier.fillMaxWidth(),
            )
            if (template.languages.size == 1) {
                Hint(stringResource(R.string.new_project_language_only, template.displayName, languageLabel(template.languages.first())))
            }
        }
        Column {
            FieldLabel(stringResource(R.string.new_project_standard))
            SegmentedChoice(
                options = ProjectOptions.standardsFor(language),
                selected = standard,
                onSelect = onStandard,
                label = { it },
                modifier = Modifier.fillMaxWidth(),
            )
        }
        Column {
            FieldLabel(stringResource(R.string.new_project_build_system))
            SegmentedChoice(
                options = template.buildSystems,
                selected = buildSystem,
                onSelect = onBuildSystem,
                label = { it.displayName },
                modifier = Modifier.fillMaxWidth(),
            )
            Hint(
                when (buildSystem) {
                    BuildSystemKind.SINGLE -> stringResource(R.string.new_project_build_single_hint)
                    BuildSystemKind.CMAKE -> stringResource(R.string.new_project_build_cmake_hint)
                    BuildSystemKind.MAKE -> stringResource(R.string.new_project_build_make_hint)
                    BuildSystemKind.NINJA -> stringResource(R.string.new_project_build_ninja_hint)
                    BuildSystemKind.MESON -> stringResource(R.string.new_project_build_meson_hint)
                },
            )
        }
    }
}

@Composable
private fun DisplayOptions(orientation: ExportSettings.Orientation, onOrientation: (ExportSettings.Orientation) -> Unit) {
    FormSection(stringResource(R.string.new_project_section_display)) {
        Column {
            FieldLabel(stringResource(R.string.new_project_orientation))
            SegmentedChoice(
                options = listOf(
                    ExportSettings.Orientation.UNSPECIFIED,
                    ExportSettings.Orientation.SENSOR_PORTRAIT,
                    ExportSettings.Orientation.SENSOR_LANDSCAPE,
                ),
                selected = orientation,
                onSelect = onOrientation,
                label = {
                    when (it) {
                        ExportSettings.Orientation.SENSOR_PORTRAIT -> stringResource(R.string.common_orientation_portrait)
                        ExportSettings.Orientation.SENSOR_LANDSCAPE -> stringResource(R.string.common_orientation_landscape)
                        else -> stringResource(R.string.common_orientation_auto)
                    }
                },
                modifier = Modifier.fillMaxWidth(),
            )
            Hint(stringResource(R.string.new_project_orientation_hint))
        }
    }
}

/** What Create will make: template, language, build system and where it goes. */
@Composable
private fun CreateSummary(template: ProjectTemplate, name: String, options: ProjectOptions, location: File?, nameError: String?) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        // The template's own icon until the user picks a look for the project.
        if (options.appearance.isAutomatic) TemplateBadge(template, size = 36) else ProjectBadge(options.appearance, template.runtime, name.ifEmpty { "project" })
        Spacer(Modifier.width(10.dp))
        Column(Modifier.weight(1f)) {
            Text(
                name.ifEmpty { stringResource(R.string.new_project_unnamed) },
                style = MaterialTheme.typography.titleSmall,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            val where = (location?.path ?: "NativeForge") + "/" + name.ifEmpty { "…" }
            Text(
                nameError ?: "${template.displayName} · ${options.standard} · ${options.buildSystem.displayName} · $where",
                style = MaterialTheme.typography.labelSmall,
                color = if (nameError != null) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

@Composable
private fun DetailLine(label: String, value: String) {
    Row {
        Text(label, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.width(64.dp))
        Text(value, style = MaterialTheme.typography.labelSmall, modifier = Modifier.weight(1f))
    }
}

@Composable
private fun Hint(text: String, modifier: Modifier = Modifier) {
    Text(text, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = modifier.padding(top = 4.dp))
}

private fun languageLabel(language: Language): String = if (language == Language.C) "C" else "C++"

@Composable
private fun runsIn(runtime: RuntimeKind): String = when (runtime) {
    RuntimeKind.CONSOLE -> stringResource(R.string.new_project_runs_console)
    RuntimeKind.SDL3 -> stringResource(R.string.new_project_runs_sdl3)
    RuntimeKind.NATIVE_ACTIVITY -> stringResource(R.string.new_project_runs_native_activity)
    RuntimeKind.SDL2 -> stringResource(R.string.new_project_runs_sdl2)
}

private fun templateIcon(template: ProjectTemplate): ImageVector = when (template.id) {
    "console" -> Icons.Filled.Terminal
    "ncurses-tui" -> Icons.Filled.GridView
    "multi-file" -> Icons.Filled.Folder
    "unit-tests" -> Icons.Filled.Science
    "raylib" -> Icons.Filled.SportsEsports
    "sdl3", "sdl2" -> Icons.Filled.Layers
    "imgui" -> Icons.Filled.Dashboard
    "vulkan" -> Icons.Filled.Bolt
    "sfml" -> Icons.Filled.Brush
    "allegro" -> Icons.Filled.SportsBasketball
    "opengles" -> Icons.Filled.Gradient
    "slint" -> Icons.Filled.Palette
    "slint-dashboard" -> Icons.Filled.Speed
    "raylib-physics" -> Icons.Filled.Category
    "raylib-3d-physics" -> Icons.Filled.ViewInAr
    "voxel-sandbox" -> Icons.Filled.Terrain
    "lvgl" -> Icons.Filled.Widgets
    "lvgl-widgets-demo" -> Icons.Filled.Apps
    "lvgl-tasks" -> Icons.Filled.Checklist
    "lvgl-calculator" -> Icons.Filled.Calculate
    "gles-cube" -> Icons.Filled._3dRotation
    "sdl3-synth" -> Icons.Filled.Piano
    "sdl3-snake" -> Icons.Filled.VideogameAsset
    "raylib-paint" -> Icons.Filled.FormatPaint
    "ecs-particles" -> Icons.Filled.AutoAwesome
    "android-console" -> Icons.Filled.Android
    "android-raylib" -> Icons.Filled.PhoneAndroid
    "sdl3-nfc" -> Icons.Filled.Nfc
    "sdl3-documents" -> Icons.Filled.Save
    "sdl3-file-explorer" -> Icons.Filled.FolderOpen
    "lua-console" -> Icons.Filled.Code
    "sqlite-todo" -> Icons.Filled.Storage
    "json-contacts" -> Icons.Filled.Contacts
    else -> Icons.Filled.Terminal
}
