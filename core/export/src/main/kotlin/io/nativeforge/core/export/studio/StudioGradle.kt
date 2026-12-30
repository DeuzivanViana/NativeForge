package io.nativeforge.core.export.studio

import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import java.io.File

/** Fills in the `@NAME@` marks that depend on the project in the template's Gradle files. */
internal object StudioGradle {

    val FILES = setOf("settings.gradle.kts", "app/build.gradle.kts")

    private val MARK = Regex("@([A-Z_]+)@")

    fun fill(text: String, tokens: Map<String, String>): String =
        MARK.replace(text) { mark -> requireNotNull(tokens[mark.groupValues[1]]) { "The Android Studio template has an unknown mark: ${mark.value}" } }

    fun tokens(request: StudioExportRequest): Map<String, String> {
        val config = request.project.config
        val settings = request.settings
        val targets = StudioCMake.buildTargets(config)
        return mapOf(
            "PROJECT_NAME" to escape(gradleName(request.project.name)),
            "APPLICATION_ID" to settings.packageId,
            "TARGET_SDK" to settings.targetSdk.toString(),
            "VERSION_CODE" to settings.versionCode.toString(),
            "VERSION_NAME" to escape(settings.versionName),
            "CMAKE_LISTS" to when (config.buildSystem) {
                BuildSystemKind.CMAKE -> "src/main/cpp/CMakeLists.txt"
                BuildSystemKind.SINGLE -> "../nativeforge/builtin/CMakeLists.txt"
                else -> "../nativeforge/external/CMakeLists.txt"
            },
            "CMAKE" to (newerCMake(request.project) ?: DEFAULT_CMAKE),
            "CMAKE_TARGETS" to if (targets.isEmpty()) "" else "            targets += listOf(${targets.joinToString { "\"${escape(it)}\"" }})\n",
            "DEBUG_PRESET" to preset(config, config.cmakePreset),
            "RELEASE_PRESET" to preset(config, config.cmakeReleasePreset.ifBlank { config.cmakePreset }),
            "PROJECT_ASSETS" to if (settings.bundleAssets) PROJECT_ASSETS else "",
        )
    }

    /**
     * The CMake for a project that needs a newer one than [DEFAULT_CMAKE]: its CMakeLists.txt or its
     * presets say so. Gradle does not install this one by itself, so README.md explains how to.
     */
    fun newerCMake(project: Project): String? {
        val config = project.config
        if (config.buildSystem != BuildSystemKind.CMAKE) return null
        fun read(name: String) = File(project.root, name).takeIf { it.isFile }?.readText().orEmpty()
        val needed = MINIMUM.find(read("CMakeLists.txt"))?.let { it.groupValues[1].toInt() to it.groupValues[2].toInt() } ?: (0 to 0)
        val presets = if (config.cmakePreset.isBlank()) 0 else PRESETS_VERSION.find(read("CMakePresets.json"))?.groupValues?.get(1)?.toInt() ?: 0
        return when {
            needed.first >= 4 || presets > 10 -> "4.1.2"
            needed.first == 3 && needed.second > 22 || presets > 3 -> "3.31.6"
            else -> null
        }
    }

    /** The only CMake that the Android Gradle Plugin installs by itself. */
    private const val DEFAULT_CMAKE = "3.22.1"
    private val MINIMUM = Regex("""^\s*cmake_minimum_required\s*\(\s*VERSION\s+(\d{1,4})\.(\d{1,4})""", setOf(RegexOption.IGNORE_CASE, RegexOption.MULTILINE))
    private val PRESETS_VERSION = Regex(""""version"\s*:\s*(\d{1,4})""")

    private fun preset(config: ProjectConfig, name: String): String =
        if (config.buildSystem != BuildSystemKind.CMAKE || config.cmakePreset.isBlank()) "" else ", \"--preset=${escape(name.trim())}\""

    /** Gradle refuses these characters in a project's name. */
    private fun gradleName(name: String): String = SourceArchive.folderName(name)

    /** [value] inside a Kotlin string literal. */
    fun escape(value: String): String = value.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$")

    private val PROJECT_ASSETS = """
        extensions.configure<ApplicationAndroidComponentsExtension> {
            onVariants { variant ->
                val name = variant.name.replaceFirstChar(Char::uppercase)
                val projectAssets = tasks.register<ProjectAssetsTask>("copy${'$'}{name}ProjectAssets") {
                    assets.from("src/main/cpp/assets")
                }
                variant.sources.assets?.addGeneratedSourceDirectory(projectAssets, ProjectAssetsTask::outputDirectory)
            }
        }

    """.trimIndent() + "\n"
}
