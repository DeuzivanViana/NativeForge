package io.nativeforge.core.usecases

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.export.studio.StudioArchive
import io.nativeforge.core.export.studio.StudioExportRequest
import io.nativeforge.core.export.studio.StudioPackage
import io.nativeforge.core.export.studio.StudioProjectExporter
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.source.PackageIndex
import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import java.io.File
import java.util.zip.ZipFile

/** A project written for Android Studio, and what its owner has to know before building it. */
data class StudioExport(
    val zip: File,
    /** The project's packages that only exist on the phone (Termux's, or from the user's own repositories). */
    val missingPackages: List<String> = emptyList(),
    /** The project's own `.a` and `.so` files: usually built for one architecture only. */
    val prebuiltLibraries: List<String> = emptyList(),
)

/**
 * Exports a project as a Gradle project for Android Studio (see [StudioProjectExporter]).
 *
 * Nothing is built or installed here: the exported project names the bundled libraries for every
 * architecture, from the index inside the template, and downloads them where it is built.
 *
 * @param licenseNotices the notices of an app with these packages (see [ExportLicenses.forStudio]).
 * @param writeProject normally [StudioProjectExporter.export].
 */
class ExportStudioUseCase(
    private val licenseNotices: (List<String>, String) -> String,
    private val writeProject: (StudioExportRequest) -> Outcome<File>,
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
) {
    /** [template]: copies the project template out of the app, when needed. [iconForeground]: see [ExportAppUseCase.Input]. */
    suspend fun export(
        project: Project,
        settings: ExportSettings,
        template: () -> File,
        outputDirectory: File,
        iconForeground: () -> ByteArray? = { null },
    ): Outcome<StudioExport> = withContext(dispatchers.io) {
        val templateZip = template()
        val index = readIndex(templateZip)
        val (packages, missing) = resolve(project.config.buildSystem.toolPackages, project.config.packages, index)
        val request = StudioExportRequest(
            template = templateZip,
            outputZip = File(outputDirectory, StudioProjectExporter.outputFileName(project)),
            project = project,
            settings = settings,
            packages = packages,
            iconForegroundPng = iconForeground(),
            licenseNotices = licenseNotices(packages.map { it.name }, settings.appName),
        )
        when (val result = writeProject(request)) {
            is Outcome.Success -> Outcome.Success(
                StudioExport(
                    zip = result.value,
                    missingPackages = missing,
                    prebuiltLibraries = StudioProjectExporter.sources(project)
                        .filter { (_, file) -> SourceArchive.isLibrary(file) }.map { it.first },
                ),
            )
            is Outcome.Failure -> result
        }
    }

    private fun readIndex(template: File): List<PackageInfo> = ZipFile(template).use { zip ->
        val entry = requireNotNull(zip.getEntry(StudioProjectExporter.PACKAGE_INDEX)) { "The Android Studio template has no package index" }
        json.decodeFromString(PackageIndex.serializer(), zip.getInputStream(entry).bufferedReader().readText()).packages
    }

    companion object {
        private const val ASSET_PREFIX = "asset:packages/"

        private val json = Json { ignoreUnknownKeys = true }

        /**
         * The packages [names] need from [index], dependencies first as in
         * [io.nativeforge.core.packages.PackageManager.nativeDependencies], and the names it does not
         * have for the exported project: unknown ones and tools that need the phone's Python (Cython).
         * [tools] are the build system's own packages (Meson, which runs on the computer's Python).
         */
        internal fun resolve(tools: List<String>, names: List<String>, index: List<PackageInfo>): Pair<List<StudioPackage>, List<String>> {
            val byName = index.groupBy { it.name }.filterValues { entries -> entries.none { it.build.tools.isNotEmpty() && it.name !in tools } }
            val ordered = LinkedHashMap<String, StudioPackage>()
            val visiting = HashSet<String>()
            fun visit(name: String) {
                val entries = byName[name] ?: return
                if (!visiting.add(name)) return
                entries.first().depends.forEach { visit(it.substringBefore(' ')) }
                ordered[name] = toStudioPackage(entries)
            }
            (tools + names).forEach(::visit)
            return ordered.values.toList() to names.filter { it !in byName }.distinct()
        }

        private fun toStudioPackage(entries: List<PackageInfo>): StudioPackage {
            val info = entries.first()
            val build = info.build
            return StudioPackage(
                name = info.name,
                version = info.version,
                archives = entries.associate {
                    it.architecture to StudioArchive(it.downloadUrl.removePrefix(ASSET_PREFIX), requireNotNull(it.sha256) { "${it.name} has no SHA-256" })
                },
                includeDirs = build.includeDirs,
                libDirs = build.libDirs,
                linkLibraries = build.linkLibraries,
                compileFlags = build.compileFlags,
                linkFlags = build.linkFlags,
                runtimeLibraries = build.runtimeLibraries,
                slintArguments = build.generators.firstOrNull { it.inputExtension == "slint" }?.arguments.orEmpty(),
            )
        }
    }
}
