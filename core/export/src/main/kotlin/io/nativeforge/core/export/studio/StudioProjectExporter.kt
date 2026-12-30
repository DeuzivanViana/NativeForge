package io.nativeforge.core.export.studio

import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.outcomeOf
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.ExportValidator
import io.nativeforge.core.export.exportedLaunchSpec
import io.nativeforge.core.export.license.LicenseNotices
import io.nativeforge.core.project.ProjectJson
import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.runtime.LaunchSpec
import org.apache.commons.compress.archivers.zip.ZipArchiveEntry
import org.apache.commons.compress.archivers.zip.ZipArchiveOutputStream
import java.io.File
import java.io.InputStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.zip.ZipFile

/** Everything needed to write a project as an Android Studio one. */
data class StudioExportRequest(
    /** The IDE's `studio-template.zip`: the Gradle files and the sources of the runtime that hosts programs. */
    val template: File,
    val outputZip: File,
    val project: Project,
    val settings: ExportSettings,
    /** The project's libraries and what they depend on, dependencies first. */
    val packages: List<StudioPackage>,
    /** As in [io.nativeforge.core.export.ExportRequest.iconForegroundPng]. */
    val iconForegroundPng: ByteArray? = null,
    val licenseNotices: String? = null,
)

/**
 * Writes a project as a zip that Android Studio and `./gradlew` build into the same app as
 * [ApkExporter]: the same manifest, host activities (as source), launch spec, icon, notices,
 * libraries and compiler flags. Only the compiler is another one, the NDK's.
 *
 * The project itself goes unchanged to `app/src/main/cpp/`, with its `nativeforge.json`.
 * The signing key never goes in: the zip is made to be shared.
 */
class StudioProjectExporter {

    fun export(request: StudioExportRequest): Outcome<File> {
        val problems = ExportValidator.validate(request.settings)
        if (problems.isNotEmpty()) return Outcome.Failure(NfError.Validation(problems.joinToString("\n")))
        return outcomeOf(errorFactory = { NfError.Io("Export failed: ${it.message}", it) }) {
            request.outputZip.absoluteFile.parentFile.mkdirs()
            // Moved over the previous export only when complete.
            val partial = File(request.outputZip.path + ".partial")
            try {
                ZipArchiveOutputStream(partial).use { write(request, it) }
                Files.move(partial.toPath(), request.outputZip.toPath(), StandardCopyOption.REPLACE_EXISTING)
            } finally {
                partial.delete()
            }
            request.outputZip
        }
    }

    private fun write(request: StudioExportRequest, zip: ZipArchiveOutputStream) {
        val folder = SourceArchive.folderName(request.project.name)
        fun put(path: String, content: InputStream) {
            val entry = ZipArchiveEntry("$folder/$path")
            // Unix permissions, so ./gradlew runs right after unpacking.
            entry.unixMode = if (path == "gradlew") EXECUTABLE else REGULAR
            zip.putArchiveEntry(entry)
            content.use { it.copyTo(zip) }
            zip.closeArchiveEntry()
        }
        fun put(path: String, text: String) = put(path, text.toByteArray().inputStream())

        val config = request.project.config
        val tokens = StudioGradle.tokens(request)
        var packageUrls = emptyList<String>()
        ZipFile(request.template).use { template ->
            template.entries().asSequence().filterNot { it.isDirectory }.forEach { entry ->
                val content = template.getInputStream(entry)
                when (val name = entry.name) {
                    PACKAGE_URLS -> packageUrls = content.bufferedReader().readLines().filter(String::isNotBlank)
                    PACKAGE_INDEX -> content.close()
                    in StudioGradle.FILES -> put(name, StudioGradle.fill(content.bufferedReader().readText(), tokens))
                    MANIFEST -> put(name, StudioManifest.fill(content.bufferedReader().readText(), request.settings))
                    ICON -> put(name, request.iconForegroundPng?.inputStream() ?: content)
                    else -> put(name, content)
                }
            }
        }
        require(packageUrls.isNotEmpty()) { "The Android Studio template is damaged" }
        put("nativeforge/project.cmake", StudioCMake.projectFile(request.project, request.packages, packageUrls))
        put("README.md", StudioReadme.text(request))

        val preload = listOf("libc++_shared.so") + request.packages.flatMap { it.runtimeLibraries }.map { it.substringAfterLast('/') }
        put(
            "app/src/main/assets/${LaunchSpec.ASSET_PATH}",
            ProjectJson.encodeToString(LaunchSpec.serializer(), exportedLaunchSpec(config.runtime, request.settings, config.runArguments, preload.distinct())),
        )
        request.licenseNotices?.let { put("app/src/main/assets/${LicenseNotices.FILE_NAME}", it) }
        sources(request.project).forEach { (path, file) ->
            put("$PROJECT_FOLDER/${SourceArchive.entryPath(path)}", file.inputStream())
        }
    }

    companion object {
        /** Where the project's own files are in the exported one. */
        const val PROJECT_FOLDER = "app/src/main/cpp"

        /** Files of the template for the exporter, which do not go into the project. */
        const val PACKAGE_INDEX = "nativeforge-export/index.json"
        const val PACKAGE_URLS = "nativeforge-export/package-urls.txt"

        private const val MANIFEST = "app/src/main/AndroidManifest.xml"
        private const val ICON = "app/src/main/res/drawable-nodpi/${ApkExporter.ICON_FOREGROUND}"
        private const val REGULAR = 0b110_100_100
        private const val EXECUTABLE = 0b111_101_101

        /**
         * The project's files that go into the exported one. Libraries among them were put there by
         * the user, except after Make or Ninja, whose builds leave their own next to the sources.
         */
        fun sources(project: Project): List<Pair<String, File>> =
            SourceArchive.entries(project.root, prebuiltLibraries = project.config.buildSystem !in setOf(BuildSystemKind.MAKE, BuildSystemKind.NINJA))

        /** `<project>-android-studio.zip`. */
        fun outputFileName(project: Project): String = "${SourceArchive.folderName(project.name)}-android-studio.zip"
    }
}
