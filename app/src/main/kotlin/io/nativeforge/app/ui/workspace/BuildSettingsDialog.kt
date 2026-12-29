package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import io.nativeforge.app.R
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.CMakeGenerator
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.FormSection
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.NfTextField
import io.nativeforge.core.ui.component.SegmentedChoice
import io.nativeforge.core.ui.component.SwitchRow
import java.io.File

/**
 * How the project is built and run. Each build system is independent: CMake (with Ninja
 * or Makefiles), a hand-written Makefile, a build.ninja, or NativeForge's built-in build.
 */
@Composable
fun BuildSettingsDialog(project: Project, onSave: ((ProjectConfig) -> ProjectConfig) -> Unit, onDismiss: () -> Unit) {
    val config = project.config
    var buildSystem by remember { mutableStateOf(config.buildSystem) }
    var generator by remember { mutableStateOf(config.cmakeGenerator) }
    var cmakePreset by remember { mutableStateOf(config.cmakePreset) }
    var cmakeReleasePreset by remember { mutableStateOf(config.cmakeReleasePreset) }
    var runtime by remember { mutableStateOf(config.runtime) }
    var cmakeTarget by remember { mutableStateOf(config.cmakeTarget) }
    var runTarget by remember { mutableStateOf(config.runTarget) }
    var buildTarget by remember { mutableStateOf(config.buildTarget) }
    var arguments by remember { mutableStateOf(config.buildArguments.joinToString(" ")) }
    var mesonOptions by remember { mutableStateOf(config.mesonOptions.entries.joinToString(" ") { (k, v) -> "$k=$v" }) }
    var artifact by remember { mutableStateOf(config.artifactPath.orEmpty()) }
    var sourceDir by remember { mutableStateOf(config.sourceDir) }
    var precompiledHeader by remember { mutableStateOf(config.precompiledHeader.orEmpty()) }
    var compilerCache by remember { mutableStateOf(config.compilerCache) }
    var buildJobs by remember { mutableStateOf(config.ownBuildJobs) }
    var performanceOverlay by remember { mutableStateOf(config.performanceOverlay) }
    val scripts = remember(project.root) {
        BuildSystemKind.entries.associateWith { kind ->
            when (kind) {
                BuildSystemKind.SINGLE -> true
                BuildSystemKind.MAKE -> listOf("GNUmakefile", "makefile", "Makefile").any { File(project.root, it).isFile }
                else -> File(project.root, kind.scriptFile!!).isFile
            }
        }
    }

    NfDialog(
        title = stringResource(R.string.build_settings_title),
        subtitle = project.name,
        onDismiss = onDismiss,
        actions = {
            DialogSecondaryButton(stringResource(R.string.action_cancel), onDismiss)
            DialogPrimaryButton(stringResource(R.string.action_save), {
                onSave {
                    it.copy(
                        buildSystem = buildSystem,
                        cmakeGenerator = generator,
                        cmakePreset = cmakePreset.trim(),
                        cmakeReleasePreset = cmakeReleasePreset.trim(),
                        runtime = runtime,
                        cmakeTarget = cmakeTarget.trim(),
                        runTarget = runTarget.trim(),
                        buildTarget = buildTarget.trim(),
                        buildArguments = arguments.split(' ').map(String::trim).filter(String::isNotEmpty),
                        mesonOptions = parseOptions(mesonOptions),
                        artifactPath = artifact.trim().trimStart('/').ifEmpty { null },
                        sourceDir = sourceDir.trim().trimStart('/').ifEmpty { "." },
                        precompiledHeader = precompiledHeader.trim().trimStart('/').ifEmpty { null },
                        compilerCache = compilerCache,
                        buildJobs = buildJobs,
                        performanceOverlay = performanceOverlay,
                    )
                }
                onDismiss()
            })
        },
    ) {
        Column(
            Modifier.verticalScroll(rememberScrollState()).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            FormSection(stringResource(R.string.build_settings_section_build_with)) {
                SegmentedChoice(
                    options = BuildSystemKind.entries,
                    selected = buildSystem,
                    onSelect = { buildSystem = it },
                    label = { it.displayName },
                    enabled = { scripts.getValue(it) },
                    modifier = Modifier.fillMaxWidth(),
                )
                SettingsHint(
                    when (buildSystem) {
                        BuildSystemKind.SINGLE -> stringResource(R.string.build_settings_single_hint)
                        BuildSystemKind.CMAKE -> stringResource(R.string.build_settings_cmake_hint)
                        BuildSystemKind.MAKE -> stringResource(R.string.build_settings_make_hint)
                        BuildSystemKind.NINJA -> stringResource(R.string.build_settings_ninja_hint)
                        BuildSystemKind.MESON -> stringResource(R.string.build_settings_meson_hint)
                    },
                )
                if (scripts.values.count { it } < BuildSystemKind.entries.size) {
                    SettingsHint(stringResource(R.string.build_settings_greyed_hint))
                }
                when (buildSystem) {
                    BuildSystemKind.CMAKE -> {
                        CMakePresetFields(
                            root = project.root,
                            preset = cmakePreset,
                            onPreset = { cmakePreset = it },
                            releasePreset = cmakeReleasePreset,
                            onReleasePreset = { cmakeReleasePreset = it },
                        )
                        FieldLabel(stringResource(R.string.build_settings_cmake_generator))
                        SegmentedChoice(
                            options = CMakeGenerator.entries,
                            selected = generator,
                            onSelect = { generator = it },
                            label = { it.cmakeName },
                            modifier = Modifier.fillMaxWidth(),
                        )
                        NfTextField(cmakeTarget, { cmakeTarget = it }, label = stringResource(R.string.build_settings_target), placeholder = stringResource(R.string.build_settings_all_targets), monospace = true)
                        NfTextField(
                            runTarget,
                            { runTarget = it },
                            label = stringResource(R.string.build_settings_run_target),
                            placeholder = stringResource(R.string.build_settings_run_target_placeholder),
                            supportingText = stringResource(R.string.build_settings_run_target_hint),
                            monospace = true,
                        )
                    }
                    BuildSystemKind.MAKE, BuildSystemKind.NINJA ->
                        NfTextField(buildTarget, { buildTarget = it }, label = stringResource(R.string.build_settings_target), placeholder = stringResource(R.string.build_settings_default_target), monospace = true)
                    BuildSystemKind.MESON -> {
                        NfTextField(buildTarget, { buildTarget = it }, label = stringResource(R.string.build_settings_target), placeholder = stringResource(R.string.build_settings_all_targets), monospace = true)
                        NfTextField(
                            runTarget,
                            { runTarget = it },
                            label = stringResource(R.string.build_settings_run_target),
                            placeholder = stringResource(R.string.build_settings_run_target_placeholder),
                            supportingText = stringResource(R.string.build_settings_run_target_meson_hint),
                            monospace = true,
                        )
                        NfTextField(
                            mesonOptions,
                            { mesonOptions = it },
                            label = stringResource(R.string.build_settings_meson_options),
                            placeholder = "warning_level=3 b_sanitize=address",
                            supportingText = stringResource(R.string.build_settings_meson_options_hint),
                            monospace = true,
                        )
                    }
                    BuildSystemKind.SINGLE -> {
                        NfTextField(sourceDir, { sourceDir = it }, label = stringResource(R.string.build_settings_source_folder), placeholder = stringResource(R.string.build_settings_source_folder_placeholder), monospace = true)
                        NfTextField(
                            precompiledHeader,
                            { precompiledHeader = it },
                            label = stringResource(R.string.build_settings_pch),
                            placeholder = stringResource(R.string.build_settings_pch_placeholder),
                            supportingText = stringResource(R.string.build_settings_pch_hint),
                            monospace = true,
                        )
                    }
                }
                BuildJobsField(buildJobs, { buildJobs = it })
                SwitchRow(
                    title = stringResource(R.string.build_settings_ccache),
                    checked = compilerCache,
                    onCheckedChange = { compilerCache = it },
                    subtitle = stringResource(R.string.build_settings_ccache_summary),
                )
                if (buildSystem != BuildSystemKind.SINGLE) {
                    NfTextField(
                        arguments,
                        { arguments = it },
                        label = stringResource(R.string.build_settings_extra_args),
                        placeholder = if (buildSystem == BuildSystemKind.CMAKE) stringResource(R.string.build_settings_extra_args_cmake_placeholder) else "VERBOSE=1",
                        monospace = true,
                    )
                }
            }
            FormSection(stringResource(R.string.build_settings_section_run_as)) {
                SegmentedChoice(
                    options = listOf(RuntimeKind.CONSOLE, RuntimeKind.NATIVE_ACTIVITY, RuntimeKind.SDL3, RuntimeKind.SDL2),
                    selected = runtime,
                    onSelect = { runtime = it },
                    label = {
                        when (it) {
                            RuntimeKind.CONSOLE -> stringResource(R.string.common_terminal)
                            RuntimeKind.NATIVE_ACTIVITY -> "NativeActivity"
                            RuntimeKind.SDL2 -> "SDL2"
                            else -> "SDL3"
                        }
                    },
                    modifier = Modifier.fillMaxWidth(),
                )
                SettingsHint(
                    if (runtime == RuntimeKind.CONSOLE) {
                        stringResource(R.string.build_settings_run_console_hint)
                    } else {
                        stringResource(R.string.build_settings_run_graphical_hint)
                    },
                )
                NfTextField(
                    artifact,
                    { artifact = it },
                    label = stringResource(R.string.build_settings_program_file),
                    placeholder = if (buildSystem == BuildSystemKind.SINGLE) "build/debug/…" else stringResource(R.string.build_settings_found_automatically),
                    supportingText = stringResource(R.string.build_settings_program_file_hint),
                    monospace = true,
                )
                SwitchRow(
                    title = stringResource(R.string.build_settings_overlay),
                    checked = performanceOverlay,
                    onCheckedChange = { performanceOverlay = it },
                    subtitle = if (runtime == RuntimeKind.CONSOLE) {
                        stringResource(R.string.build_settings_overlay_console_summary)
                    } else {
                        stringResource(R.string.build_settings_overlay_graphical_summary)
                    },
                )
            }
        }
    }
}

@Composable
internal fun SettingsHint(text: String) {
    Text(text, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
}

/** `key=value` pairs separated by spaces (Meson's `-D` options); words without `=` are dropped. */
internal fun parseOptions(text: String): Map<String, String> =
    text.split(' ', '\n').map(String::trim).filter { '=' in it && !it.startsWith('=') }
        .associate { it.substringBefore('=').removePrefix("-D") to it.substringAfter('=') }
