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

/**
 * Determines how the compiled program is hosted when it runs.
 * Console programs are executables run inside a terminal; every other kind
 * is a shared library loaded by a host activity.
 */
@Serializable
enum class RuntimeKind(val producesSharedLibrary: Boolean) {
    /** Executable attached to a terminal (stdin/stdout). */
    @SerialName("console") CONSOLE(false),

    /** Shared library hosted by an SDL2 activity (entry point: SDL_main). */
    @SerialName("sdl2") SDL2(true),

    /** Shared library hosted by an SDL3 activity (entry point: SDL_main). */
    @SerialName("sdl3") SDL3(true),

    /**
     * Shared library exporting ANativeActivity_onCreate, usually via
     * android_native_app_glue. Used by raylib, SFML and raw OpenGL ES / EGL code.
     */
    @SerialName("native_activity") NATIVE_ACTIVITY(true),
}

@Serializable
enum class BuildType {
    @SerialName("debug") DEBUG,
    @SerialName("release") RELEASE,
}

/** Settings used when the project is exported as a standalone APK. */
@Serializable
data class ExportSettings(
    val appName: String,
    val packageId: String,
    val versionName: String = "1.0",
    val versionCode: Int = 1,
    val orientation: Orientation = Orientation.UNSPECIFIED,
    val abis: List<String> = emptyList(),
    /** Launcher icon: an image file relative to the project root, or null for the default icon. */
    val iconPath: String? = null,
    /** Scale the icon image to fill the whole icon shape (true) or fit it inside the safe zone (false). */
    val iconFill: Boolean = true,
    /** Hide the status and navigation bars while the program runs (graphical programs). */
    val immersive: Boolean = true,
    /** Keep the screen on while the program runs. */
    val keepScreenOn: Boolean = false,
    /** Copy the project's `assets/` folder into the APK, readable as `assets/<file>`. */
    val bundleAssets: Boolean = true,
    /** Optimized build (-O2) instead of a debug build (-O0 -g). */
    val releaseBuild: Boolean = true,
    /** APK to install or share, or an Android App Bundle for Google Play. */
    val format: Format = Format.APK,
    /** Id of a keystore saved in the IDE (see the app's signing keys), or null for the device key. */
    val signingKeyId: String? = null,
    /**
     * Android permissions the exported app declares (`<uses-permission>`), as full names such
     * as `android.permission.CAMERA`. See [AppPermission] for the ones the export screen offers.
     */
    val permissions: List<String> = emptyList(),
    /** API level the exported app targets, one of [TargetSdk.ALL]. */
    val targetSdk: Int = TargetSdk.DEFAULT,
) {
    @Serializable
    enum class Format(val displayName: String, val extension: String) {
        @SerialName("apk") APK("APK", "apk"),
        @SerialName("aab") AAB("App Bundle (AAB)", "aab"),
    }

    /** Screen orientation; [androidValue] is the `android:screenOrientation` enum value. */
    @Serializable
    enum class Orientation(val displayName: String, val androidValue: Int) {
        @SerialName("unspecified") UNSPECIFIED("Auto", -1),
        @SerialName("portrait") PORTRAIT("Portrait", 1),
        @SerialName("landscape") LANDSCAPE("Landscape", 0),
        @SerialName("sensor_portrait") SENSOR_PORTRAIT("Portrait (both ways)", 7),
        @SerialName("sensor_landscape") SENSOR_LANDSCAPE("Landscape (both ways)", 6),
        @SerialName("full_sensor") FULL_SENSOR("Any rotation", 10),
    }
}

private const val READ_EXTERNAL_STORAGE = "android.permission.READ_EXTERNAL_STORAGE"
private const val WRITE_EXTERNAL_STORAGE = "android.permission.WRITE_EXTERNAL_STORAGE"

/**
 * Permissions the export screen offers, each a group of Android permission names.
 * [runtime] ones are "dangerous": the exported app asks the user for them when it starts.
 */
enum class AppPermission(
    val displayName: String,
    val description: String,
    val androidNames: List<String>,
    val runtime: Boolean = false,
) {
    INTERNET("Internet", "Network sockets, HTTP and online games", listOf("android.permission.INTERNET", "android.permission.ACCESS_NETWORK_STATE")),
    CAMERA("Camera", "Take pictures or read the camera stream", listOf("android.permission.CAMERA"), runtime = true),
    MICROPHONE("Microphone", "Record audio (SDL audio capture, voice)", listOf("android.permission.RECORD_AUDIO"), runtime = true),
    LOCATION("Location", "GPS and network location", listOf("android.permission.ACCESS_FINE_LOCATION", "android.permission.ACCESS_COARSE_LOCATION"), runtime = true),
    VIBRATE("Vibration", "Vibrate the phone or rumble (SDL haptics)", listOf("android.permission.VIBRATE")),
    SENSORS("Fast motion sensors", "Accelerometer and gyroscope above 200 Hz (Android 12+)", listOf("android.permission.HIGH_SAMPLING_RATE_SENSORS")),
    WAKE_LOCK("Wake lock", "Keep the CPU running while the screen is off", listOf("android.permission.WAKE_LOCK")),
    NFC("NFC", "Read NFC tags and contactless cards", listOf("android.permission.NFC")),
    NOTIFICATIONS("Notifications", "Show notifications (asked for on Android 13 and newer)", listOf("android.permission.POST_NOTIFICATIONS"), runtime = true),
    BIOMETRIC("Fingerprint and face", "Ask the owner to unlock something (USE_BIOMETRIC)", listOf("android.permission.USE_BIOMETRIC")),
    BLUETOOTH(
        "Bluetooth",
        "Scan for and connect to nearby Bluetooth devices (scanning also needs Location)",
        listOf(
            "android.permission.BLUETOOTH",
            "android.permission.BLUETOOTH_ADMIN",
            "android.permission.BLUETOOTH_SCAN",
            "android.permission.BLUETOOTH_CONNECT",
        ),
        runtime = true,
    ),
    STORAGE(
        "Shared storage",
        "Read and write files in Documents, Download and other shared folders (needed up to Android 10)",
        listOf(READ_EXTERNAL_STORAGE, WRITE_EXTERNAL_STORAGE),
        runtime = true,
    ),
    ALL_FILES(
        "All files access",
        "See and change every file in shared storage, as file managers do (the user turns it on in the system settings)",
        listOf("android.permission.MANAGE_EXTERNAL_STORAGE"),
    ),
    INSTALL_PACKAGES(
        "Install apps",
        "Open the system's installer with an APK (the user allows it once in the system settings)",
        listOf("android.permission.REQUEST_INSTALL_PACKAGES"),
    ),
    INSTALLED_APPS(
        "Installed apps",
        "List every app on the phone and ask the user to uninstall one (Google Play only accepts this from some kinds of app)",
        listOf("android.permission.QUERY_ALL_PACKAGES", "android.permission.REQUEST_DELETE_PACKAGES"),
    ),
    ;

    fun isIn(permissions: Collection<String>): Boolean = permissions.containsAll(androidNames)

    companion object {
        /**
         * True when asking for [permission] at start on Android [sdkInt] is pointless for an app that
         * targets [targetSdk]: WRITE_EXTERNAL_STORAGE grants nothing from Android 11 on to apps for
         * API 30 or newer, and READ_EXTERNAL_STORAGE is refused without a dialog from Android 13 on
         * to apps for API 33 or newer.
         */
        fun isObsoleteOn(permission: String, sdkInt: Int, targetSdk: Int): Boolean = when (permission) {
            WRITE_EXTERNAL_STORAGE -> minOf(sdkInt, targetSdk) >= 30
            READ_EXTERNAL_STORAGE -> minOf(sdkInt, targetSdk) >= 33
            else -> false
        }

        /** Adds or removes [permission]'s names in [current], keeping order and other entries. */
        fun toggle(current: List<String>, permission: AppPermission, enabled: Boolean): List<String> =
            if (enabled) (current + permission.androidNames).distinct() else current - permission.androidNames.toSet()

        /** Entries of [current] that no [AppPermission] covers (typed in by the user). */
        fun custom(current: List<String>): List<String> {
            val known = entries.flatMap { it.androidNames }.toSet()
            return current.filter { it !in known }
        }
    }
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
