package io.nativeforge.core.project.model

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** Programming language of the project's sources. */
@Serializable
enum class Language(val defaultStandard: String) {
    @SerialName("c") C("c17"),
    @SerialName("cpp") CPP("c++20"),
}

/**
 * How the project is built. Each kind is independent: a CMake project does not need
 * a Makefile and the other way round. New build systems plug in through core:build's registry.
 */
@Serializable
enum class BuildSystemKind(
    val displayName: String,
    val scriptFile: String?,
    /**
     * Packages the build system itself needs, installed before every build like the project's
     * own packages (Meson runs from the bundled `meson` package with Termux's Python).
     */
    val toolPackages: List<String> = emptyList(),
) {
    /** NativeForge compiles every source under the source folder itself; no build script. */
    @SerialName("single") SINGLE("Built-in", null),

    /** CMake configures the project's CMakeLists.txt with [ProjectConfig.cmakeGenerator], then builds. */
    @SerialName("cmake") CMAKE("CMake", "CMakeLists.txt"),

    /** GNU Make runs the project's Makefile directly. */
    @SerialName("make") MAKE("Make", "Makefile"),

    /** Ninja runs the project's build.ninja directly. */
    @SerialName("ninja") NINJA("Ninja", "build.ninja"),

    /** Meson configures the project's meson.build into a build folder, then Ninja builds it. */
    @SerialName("meson") MESON("Meson", "meson.build", toolPackages = listOf("meson")),
}

/** Generator CMake writes the build with. */
@Serializable
enum class CMakeGenerator(val cmakeName: String) {
    @SerialName("ninja") NINJA("Ninja"),
    @SerialName("makefiles") MAKEFILES("Unix Makefiles"),
}

@Serializable
enum class BuildType {
    @SerialName("debug") DEBUG,
    @SerialName("release") RELEASE,
}

/**
 * Persistent project configuration, stored as `nativeforge.json` at the project root.
 * All fields have defaults so older files keep loading when new fields are added.
 */
@Serializable
data class ProjectConfig(
    val name: String,
    val language: Language = Language.CPP,
    val standard: String = language.defaultStandard,
    val buildSystem: BuildSystemKind = BuildSystemKind.SINGLE,
    val runtime: RuntimeKind = RuntimeKind.CONSOLE,
    /** Package names from the package manager this project depends on. */
    val packages: List<String> = emptyList(),
    val compilerFlags: List<String> = emptyList(),
    val linkerFlags: List<String> = emptyList(),
    /** Extra -D definitions passed to CMake (CMake projects only). */
    val cmakeOptions: Map<String, String> = emptyMap(),
    /** Extra -D options passed to `meson setup` (Meson projects only), such as `warning_level` = `3`. */
    val mesonOptions: Map<String, String> = emptyMap(),
    /** Generator used by CMake projects. */
    val cmakeGenerator: CMakeGenerator = CMakeGenerator.NINJA,
    /**
     * Configure preset of the project's `CMakePresets.json` (or `CMakeUserPresets.json`) CMake
     * configures with (CMake projects only). Empty configures the CMakeLists.txt without one.
     */
    val cmakePreset: String = "",
    /**
     * Configure preset for release builds, such as exports, when [cmakePreset] is set. Empty
     * uses [cmakePreset] with the build type changed to Release.
     */
    val cmakeReleasePreset: String = "",
    /**
     * CMake target producing the program (CMake projects only). It must be an
     * executable for [RuntimeKind.CONSOLE] and a SHARED library otherwise.
     */
    val cmakeTarget: String = "main",
    /**
     * Target whose program runs (CMake and Meson projects), when it is not [cmakeTarget]: a
     * project that builds an application and its unit tests picks one of them here. It is
     * built along with [cmakeTarget]. Empty runs [cmakeTarget]'s program; when both are empty,
     * the build's only program, or the one that is not a test. Meson projects use [buildTarget]
     * where CMake projects use [cmakeTarget].
     */
    val runTarget: String = "",
    /** Target passed to make or ninja (also for Meson projects); empty builds the default target. */
    val buildTarget: String = "",
    /** Extra arguments for make, ninja or `cmake --build` (for example `-j4` or `VERBOSE=1`). */
    val buildArguments: List<String> = emptyList(),
    /**
     * How many files compile at the same time. Null, as in new projects, chooses by the phone's
     * cores and free memory at every build; read it through [ownBuildJobs].
     */
    val buildJobs: Int? = null,
    /**
     * The program the build produces, relative to the project root. Null uses the build
     * system's default and, for Make and Ninja, the newest program the build wrote.
     */
    val artifactPath: String? = null,
    /** Folder holding the sources, relative to the project root ("." for the root itself). */
    val sourceDir: String = Project.SOURCE_DIR,
    /** Command line arguments passed to the program when it runs. */
    val runArguments: List<String> = emptyList(),
    /**
     * Header compiled once and included in every source of the built-in build (for example
     * `src/pch.h` with the big library headers), relative to the project root. Null: none.
     */
    val precompiledHeader: String? = null,
    /** Run compiles through ccache when it is installed (built-in build, CMake, Make, Ninja). */
    val compilerCache: Boolean = true,
    /**
     * Show live performance numbers (CPU, memory, threads; FPS and frame times for graphical
     * programs) over the program when it runs from the IDE. Exported apps never show it.
     */
    val performanceOverlay: Boolean = false,
    /**
     * Opens the project for reading only: the editor and the file explorer change nothing,
     * while building and running still work. Turned on and off from the project list.
     * Read-only mode: the IDE shows, builds and runs the project, but its editor, explorer, code
     * actions and remote IDE do not change the sources. Builds, git, the terminal and the
     * settings dialogs (which write this file, also to turn the mode off) still work.
     */
    val readOnly: Boolean = false,
    /**
     * Spaces per indentation step in this project's files. Null, as in new projects, follows the
     * tab width from the IDE's settings; read it through [ownTabWidth] or [tabWidthOr].
     */
    val tabWidth: Int? = null,
    /** Icon and colour of the project in the IDE's project list; automatic by default. */
    val appearance: ProjectAppearance = ProjectAppearance(),
    /** The project's home screen widget (see [io.nativeforge.core.project.widget]). */
    val widget: WidgetSettings = WidgetSettings(),
    val export: ExportSettings = ExportSettings(appName = name, packageId = defaultPackageId(name)),
) {
    /** [tabWidth], unless a hand-edited file asks for one that makes no sense. */
    val ownTabWidth: Int? get() = tabWidth?.takeIf { it in TAB_WIDTHS }

    /** [buildJobs], unless a hand-edited file asks for none or less. Builds cap it at the phone's cores. */
    val ownBuildJobs: Int? get() = buildJobs?.takeIf { it >= 1 }

    /** The tab width to use: the project's own, or [default] (the one from Settings). */
    fun tabWidthOr(default: Int): Int = ownTabWidth ?: default

    companion object {
        /** Tab widths a hand-edited file may ask for. */
        private val TAB_WIDTHS = 1..16

        const val FILE_NAME = "nativeforge.json"

        /** Derives a valid Java package id such as `io.nativeforge.user.my_game` from a project name. */
        fun defaultPackageId(projectName: String): String {
            val segment = projectName.lowercase()
                .replace(Regex("[^a-z0-9_]"), "_")
                .trim('_')
                .ifEmpty { "app" }
                .let { if (it.first().isDigit()) "app_$it" else it }
            return "io.nativeforge.user.$segment"
        }
    }
}
