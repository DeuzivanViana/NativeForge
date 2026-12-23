package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.project.CMakePreset
import io.nativeforge.core.project.CMakePresets
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import java.io.File

/** The configure preset a CMake build uses. */
internal data class CMakePresetChoice(
    val name: String,
    /** A release build with the debug builds' preset, because the project chose no preset for it. */
    val forceRelease: Boolean = false,
    /** What the presets file says about it; null when it was not read or CMake has to report a problem. */
    val preset: CMakePreset? = null,
) {
    /**
     * Where the preset is configured: `build/<preset>`, also when its `binaryDir` says otherwise,
     * since projects on shared storage must build elsewhere and "Clean build" clears one folder.
     */
    fun buildDirectory(project: Project): File {
        val safe = name.replace(Regex("[^A-Za-z0-9_.+-]"), "_")
        // Not a hidden folder (".nativeforge" is the IDE's) nor the one of web exports.
        val folder = if (safe.startsWith(".") || safe == "web") "preset-$safe" else safe
        return File(project.buildDirectory, if (forceRelease) "$folder-release" else folder)
    }

    companion object {
        /** The preset [config] names for [buildType], or null when the project does not use presets. */
        fun name(config: ProjectConfig, buildType: BuildType): CMakePresetChoice? {
            val base = config.cmakePreset.trim().ifEmpty { return null }
            val release = config.cmakeReleasePreset.trim()
            return when {
                buildType == BuildType.DEBUG -> CMakePresetChoice(base)
                release.isNotEmpty() -> CMakePresetChoice(release)
                else -> CMakePresetChoice(base, forceRelease = true)
            }
        }

        fun of(request: BuildRequest): CMakePresetChoice? = of(request.project, request.buildType, request.allTargets)

        /** [name] with the preset read from the project; [allTargets] asks for the one that builds the tests. */
        fun of(project: Project, buildType: BuildType, allTargets: Boolean): CMakePresetChoice? {
            val choice = name(project.config, buildType) ?: return null
            val presets = CMakePresets.read(project.root) ?: return choice
            val chosen = if (allTargets && !choice.forceRelease) choice.copy(name = presets.forTests(choice.name)) else choice
            return chosen.copy(preset = presets.find(chosen.name))
        }
    }
}
