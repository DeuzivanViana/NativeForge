package io.nativeforge.buildlogic

import org.gradle.api.Project
import org.gradle.api.provider.Provider
import org.gradle.api.tasks.TaskProvider
import org.gradle.api.tasks.bundling.Zip
import org.gradle.kotlin.dsl.register

/**
 * Registers the tasks that pack `studio-template.zip`, which "Export > Android Studio project"
 * turns into a project (StudioProjectExporter in core/export):
 *
 * - `studio-template/`, its Gradle and CMake files, with the versions this build uses filled in;
 * - the sources of the runtime that exported apps run in, the same ones `:runtime-template` compiles;
 * - the index of the bundled libraries of every architecture, and where to download them.
 */
fun Project.registerStudioTemplateTask(versionName: Provider<String>): TaskProvider<StudioTemplateTask> {
    val catalog = libs
    fun version(alias: String) = catalog.findVersion(alias).get().requiredVersion
    val versions = mapOf(
        "AGP_VERSION" to version("agp"),
        "KOTLIN_VERSION" to version("kotlin"),
        "SERIALIZATION_VERSION" to version("serialization"),
        "CORE_KTX_VERSION" to version("androidx-core"),
        "TERMUX_VERSION" to version("termux"),
        "NDK_VERSION" to version("ndk"),
        "CMAKE_VERSION" to STUDIO_CMAKE,
        "COMPILE_SDK" to STUDIO_COMPILE_SDK.toString(),
        "MIN_SDK" to NativeForgeConfig.MIN_SDK.toString(),
    )
    val names = versions.keys.joinToString("|")
    val mark = Regex("@($names)@")
    val root = rootProject.layout.projectDirectory

    // This commit's files first; its hash is unknown to GitHub while it was not pushed.
    val commit = providers.exec {
        commandLine("git", "rev-parse", "HEAD")
        workingDir(root)
        isIgnoreExitValue = true
    }.standardOutput.asText.map(String::trim)
    val packageUrls = tasks.register<PackageUrlsTask>("studioPackageUrls") {
        this.commit.set(commit)
        this.versionName.set(versionName)
        output.set(layout.buildDirectory.file("studio/package-urls.txt"))
    }

    val zip = tasks.register<Zip>("zipStudioTemplate") {
        archiveFileName.set("studio-template.zip")
        destinationDirectory.set(layout.buildDirectory.dir("studio"))
        isPreserveFileTimestamps = false
        isReproducibleFileOrder = true
        includeEmptyDirs = false
        inputs.property("versions", versions)

        from(root.dir("studio-template")) {
            rename("^gitignore$", ".gitignore")
            filter { line -> mark.replace(line) { versions.getValue(it.groupValues[1]) } }
        }
        from(root) { include("gradlew", "gradlew.bat", "gradle/wrapper/**") }
        from(root.file("LICENSE.runtime")) {
            into("runtime")
            rename { "LICENSE" }
        }
        from(root.dir("runtime-template")) {
            include("proguard-rules.pro", "src/main/**")
            into("app")
        }
        listOf("metrics", "runner", "terminal").forEach { feature ->
            from(root.dir("feature/$feature")) {
                include("consumer-rules.pro", "src/main/**")
                into("runtime/$feature")
            }
        }
        RUNTIME_CORE_SOURCES.forEach { (module, files) ->
            from(root.dir("core/$module/src/main/kotlin")) {
                include(files)
                into("runtime/core/src/main/kotlin")
            }
        }
        from(root.file("app/bundled-packages/index.json")) { into("nativeforge-export") }
        from(packageUrls) { into("nativeforge-export") }
    }
    return tasks.register<StudioTemplateTask>("studioTemplate") { template.set(zip.flatMap { it.archiveFile }) }
}

/** What the program hosts use of the core modules. These files are under LICENSE.runtime too. */
private val RUNTIME_CORE_SOURCES = mapOf(
    "common" to listOf(
        "io/nativeforge/core/common/ExternalFileName.kt",
        "io/nativeforge/core/common/SafeFiles.kt",
        "io/nativeforge/core/common/ThermalLevel.kt",
        "io/nativeforge/core/common/metrics/*.kt",
    ),
    "project" to listOf(
        "io/nativeforge/core/project/ProjectJson.kt",
        "io/nativeforge/core/project/model/AppPermission.kt",
        "io/nativeforge/core/project/model/ExportSettings.kt",
        "io/nativeforge/core/project/model/RuntimeKind.kt",
        "io/nativeforge/core/project/model/TargetSdk.kt",
        "io/nativeforge/core/project/runtime/LaunchSpec.kt",
    ),
)

/** Exported projects compile against the newest API they can target. */
private const val STUDIO_COMPILE_SDK = 36

/** The only CMake that this Android Gradle Plugin installs by itself; it refuses others until the user installs them. */
private const val STUDIO_CMAKE = "3.22.1"
