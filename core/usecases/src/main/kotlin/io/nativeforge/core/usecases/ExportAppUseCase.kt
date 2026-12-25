package io.nativeforge.core.usecases

import io.nativeforge.core.build.diagnostics.BuildFailureLog
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildProgress
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.export.AbiBinaries
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.ExportRequest
import io.nativeforge.core.export.RuntimeLibraries
import io.nativeforge.core.export.signing.SigningKey
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.Abi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.withContext
import java.io.File
import java.io.IOException

/** Progress of an app export, in order; [Done] or [Failed] ends it. */
sealed interface AppExportEvent {
    /** The project's libraries are being checked, and updated when the IDE ships newer builds of them. */
    data object CheckingLibraries : AppExportEvent

    /** Progress of the install of the project's missing packages. */
    data class Installing(val event: InstallEvent) : AppExportEvent

    /** The project is being built (release or debug, as the export settings say); sent again as the build advances. */
    data class Building(val progress: BuildProgress) : AppExportEvent

    /** [fileName], an APK or an app bundle when [bundle], is being assembled and signed. */
    data class Packaging(val bundle: Boolean, val fileName: String) : AppExportEvent

    /**
     * [unalignedLibraries] names the program or libraries in it that are not ready for phones with
     * 16 KB memory pages, which Google Play refuses in updates. Worth a warning, not a failure.
     */
    data class Done(
        val file: File,
        val unalignedLibraries: List<String> = emptyList(),
        /** The notices inside the app as a file of their own, for a store page or website. */
        val licenses: File? = null,
    ) : AppExportEvent

    data class Failed(val reason: AppExportFailure) : AppExportEvent
}

/** Why an app export stopped. The screen words them; [NfError.message] is already readable. */
sealed interface AppExportFailure {
    /** The user has not trusted the project yet (see [io.nativeforge.core.project.ProjectTrust]). */
    data object Untrusted : AppExportFailure

    data class Packages(val error: NfError) : AppExportFailure

    /** The build failed or produced no program; [summary] holds its errors (see [BuildFailureLog]). */
    data class Build(val summary: String) : AppExportFailure

    data class Packaging(val error: NfError) : AppExportFailure
}

/**
 * Exports a project as a standalone Android app: builds it like the Build button does (see
 * [BuildProjectUseCase]), then assembles and signs an APK or an app bundle from the runtime
 * template. Opening the signing key and drawing the icon stay with the caller, which can ask
 * for a password and decode images.
 *
 * Unexpected errors (the template cannot be copied, a full disk) are thrown, not turned into
 * [AppExportEvent.Failed], so the caller reports them like any other crash it guards against.
 *
 * @param licenseNotices the notices of the libraries in the exported app (see [ExportLicenses.forApp]).
 * @param packageApp assembles and signs, normally [ApkExporter.export].
 */
class ExportAppUseCase(
    private val builder: BuildProjectUseCase,
    private val isTrusted: (Project) -> Boolean,
    private val licenseNotices: (Project, String) -> String,
    private val packageApp: (ExportRequest) -> Outcome<File>,
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
) {
    class Input(
        val project: Project,
        val settings: ExportSettings,
        val signingKey: SigningKey,
        /** The ABI of the program the build makes (this device's). */
        val abi: Abi,
        /** Copies the runtime template APK out of the app, when needed. */
        val templateApk: () -> File,
        /** The template's app bundle, needed only for [ExportSettings.Format.AAB]. */
        val bundleSkeleton: () -> File,
        /** Where the APK or bundle is written. */
        val outputDirectory: File,
        /** The adaptive icon's foreground PNG, or null for the default icon; called while packaging. */
        val iconForeground: () -> ByteArray? = { null },
    )

    fun export(input: Input): Flow<AppExportEvent> = flow {
        val project = input.project
        val settings = input.settings
        if (!isTrusted(project)) {
            emit(AppExportEvent.Failed(AppExportFailure.Untrusted))
            return@flow
        }

        val buildType = if (settings.releaseBuild) BuildType.RELEASE else BuildType.DEBUG
        var packagesFailed = false
        var progress = BuildProgress()
        val log = BuildFailureLog()
        var finished: BuildEvent.Finished? = null
        emit(AppExportEvent.CheckingLibraries)
        builder.build(project, buildType).collect { event ->
            when (event) {
                is ProjectBuildEvent.Install -> emit(AppExportEvent.Installing(event.event))
                is ProjectBuildEvent.PackagesFailed -> {
                    packagesFailed = true
                    emit(AppExportEvent.Failed(AppExportFailure.Packages(event.error)))
                }
                is ProjectBuildEvent.Build -> {
                    log.add(event.event)
                    val next = progress.after(event.event)
                    if (next != progress) emit(AppExportEvent.Building(next))
                    progress = next
                    if (event.event is BuildEvent.Finished) finished = event.event
                }
                // The packages are ready and the build is being planned, which can take a while.
                ProjectBuildEvent.PackagesReady -> emit(AppExportEvent.Building(progress))
                is ProjectBuildEvent.LibrariesUpdated, is ProjectBuildEvent.InstallingPackages -> Unit
            }
        }
        if (packagesFailed) return@flow
        // A failed build can still leave a program from an earlier build: never export that one.
        val artifact = finished?.result?.takeIf { it.success }?.artifact
        if (artifact == null) {
            emit(AppExportEvent.Failed(AppExportFailure.Build(log.summary())))
            return@flow
        }

        val bundle = settings.format == ExportSettings.Format.AAB
        emit(AppExportEvent.Packaging(bundle, outputFileName(settings)))
        val notices = withContext(dispatchers.io) { licenseNotices(project, settings.appName) }
        val result = withContext(dispatchers.io) {
            packageApp(
                ExportRequest(
                    templateApk = input.templateApk(),
                    bundleSkeleton = if (bundle) input.bundleSkeleton() else null,
                    outputApk = File(input.outputDirectory, outputFileName(settings)),
                    settings = settings,
                    binaries = listOf(AbiBinaries(input.abi, artifact.file, artifact.runtimeLibraries)),
                    runtime = project.config.runtime,
                    arguments = project.config.runArguments,
                    signingKey = input.signingKey,
                    iconForegroundPng = input.iconForeground(),
                    assetsDirectory = File(project.root, ApkExporter.BUNDLED_ASSETS_DIR).takeIf { settings.bundleAssets && it.isDirectory },
                    licenseNotices = notices,
                ),
            )
        }
        emit(
            when (result) {
                is Outcome.Success -> AppExportEvent.Done(
                    result.value,
                    withContext(dispatchers.io) { RuntimeLibraries.notReadyFor16Kb(artifact.file, artifact.runtimeLibraries) },
                    withContext(dispatchers.io) { saveLicenses(result.value, notices) },
                )
                is Outcome.Failure -> AppExportEvent.Failed(AppExportFailure.Packaging(result.error))
            },
        )
    }

    /** Next to the exported file. The app has the notices either way, so a failure here is no failed export. */
    private fun saveLicenses(exported: File, notices: String): File? = try {
        File(exported.path.removeSuffix(".${exported.extension}") + "-licenses.txt").apply { writeText(notices) }
    } catch (_: IOException) {
        null
    }

    companion object {
        /** `<package id>-<version>.apk` (or `.aab`). */
        fun outputFileName(settings: ExportSettings): String =
            "${settings.packageId}-${settings.versionName}.${settings.format.extension}"
    }
}
