package io.nativeforge.core.usecases

import io.nativeforge.core.build.diagnostics.BuildFailureLog
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.web.WebExport
import io.nativeforge.core.export.web.WebExportRequest
import io.nativeforge.core.export.web.WebExporter
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.model.SourceFiles
import io.nativeforge.core.toolchain.Toolchain
import io.nativeforge.core.toolchain.WasiToolchain
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.withContext
import java.io.File

/** Whether a project can be exported to the web now, checked before anything starts. */
sealed interface WebExportCheck {
    /** Only console programs run in the web page's terminal. */
    data object NotConsole : WebExportCheck

    data object Untrusted : WebExportCheck

    /** clang itself is not installed yet. */
    data object NoToolchain : WebExportCheck

    /** The WASI sysroot or the wasm linker must be downloaded first; ask the user. */
    data class NeedsDownload(val packages: List<String>, val sizeBytes: Long?) : WebExportCheck

    data object Ready : WebExportCheck
}

/** Progress of a web export, in order; [Done] or [Failed] ends it. */
sealed interface WebExportEvent {
    /** The WASI sysroot or linker is being downloaded. */
    data object Downloading : WebExportEvent

    data class InstallingPackage(val name: String) : WebExportEvent

    data object Compiling : WebExportEvent

    data object Packaging : WebExportEvent

    data class Done(val export: WebExport) : WebExportEvent

    data class Failed(val reason: WebExportFailure) : WebExportEvent
}

sealed interface WebExportFailure {
    data class Packages(val error: NfError) : WebExportFailure

    /** The project's headers could not be gathered for the web build. */
    data class Prepare(val message: String?) : WebExportFailure

    /**
     * The build failed. [summary] holds its errors; [missingLibrary] is true when the linker
     * could not find symbols, usually a library that has no web version.
     */
    data class Build(val summary: String, val missingLibrary: Boolean) : WebExportFailure

    data class Packaging(val error: NfError) : WebExportFailure
}

/**
 * Exports a console program to the web: builds it for WebAssembly (`wasm32-wasip1`) with
 * every source in its source folder, in a build folder of its own, then packages it as a
 * page and a zip (see [WebExporter]).
 *
 * @param wasi the WASI toolchain, created when first needed.
 * @param packageWeb packages the module, normally [WebExporter.export].
 */
class ExportWebUseCase(
    private val toolchain: Toolchain,
    private val wasi: () -> WasiToolchain,
    private val packages: ProjectPackages,
    private val isTrusted: (Project) -> Boolean,
    private val runBuild: (BuildRequest) -> Flow<BuildEvent>,
    private val packageWeb: (WebExportRequest) -> Outcome<WebExport>,
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
) {
    fun check(project: Project): WebExportCheck = when {
        project.config.runtime != RuntimeKind.CONSOLE -> WebExportCheck.NotConsole
        !isTrusted(project) -> WebExportCheck.Untrusted
        !toolchain.cCompiler.exists() -> WebExportCheck.NoToolchain
        else -> missingPackages().let { missing ->
            if (missing.isEmpty()) WebExportCheck.Ready
            else WebExportCheck.NeedsDownload(missing, packages.downloadSize(WasiToolchain.PACKAGE))
        }
    }

    /**
     * Downloads what [check] said is missing (the user agreed by then), builds and packages.
     * The page and the zip are written in [outputDirectory].
     */
    fun export(project: Project, settings: ExportSettings, outputDirectory: File): Flow<WebExportEvent> = flow {
        val missing = missingPackages()
        if (missing.isNotEmpty()) {
            emit(WebExportEvent.Downloading)
            var failure: NfError? = null
            packages.install(missing).collect { event ->
                when (event) {
                    is InstallEvent.Extracting -> emit(WebExportEvent.InstallingPackage(event.pkg.name))
                    is InstallEvent.Failed -> failure = event.error
                    else -> Unit
                }
            }
            failure?.let {
                emit(WebExportEvent.Failed(WebExportFailure.Packages(it)))
                return@flow
            }
        }

        val wasi = wasi()
        emit(WebExportEvent.Compiling)
        val dependencies = withContext(dispatchers.io) {
            val sources = runCatching { SourceFiles.collectSources(project.sourceDirectory) }.getOrDefault(emptyList())
            runCatching { wasi.webDependencies(packages.nativeDependencies(project.config.packages), sources) }
        }
        val request = BuildRequest(
            project = webProject(project, wasi),
            toolchain = wasi,
            buildType = if (settings.releaseBuild) BuildType.RELEASE else BuildType.DEBUG,
            dependencies = dependencies.getOrElse { error ->
                emit(WebExportEvent.Failed(WebExportFailure.Prepare(error.message)))
                return@flow
            },
        )
        var finished: BuildEvent.Finished? = null
        val log = BuildFailureLog()
        runBuild(request).collect { event ->
            if (event is BuildEvent.Finished) finished = event
            log.add(event)
        }
        val artifact = finished?.result?.takeIf { it.success }?.artifact
        if (artifact == null) {
            emit(WebExportEvent.Failed(WebExportFailure.Build(log.summary(), missingLibrary = log.undefinedSymbols.isNotEmpty())))
            return@flow
        }

        emit(WebExportEvent.Packaging)
        val name = WebExporter.fileName(project.name)
        val result = withContext(dispatchers.io) {
            packageWeb(
                WebExportRequest(
                    wasm = artifact.file,
                    title = settings.appName,
                    programName = name,
                    arguments = project.config.runArguments,
                    assetsDirectory = File(project.root, ApkExporter.BUNDLED_ASSETS_DIR).takeIf { settings.bundleAssets && it.isDirectory },
                    outputDirectory = File(outputDirectory, "${WebExporter.OUTPUT_FOLDER}/$name"),
                    outputZip = File(outputDirectory, "$name-web.zip"),
                ),
            )
        }
        emit(
            when (result) {
                is Outcome.Success -> WebExportEvent.Done(result.value)
                is Outcome.Failure -> WebExportEvent.Failed(WebExportFailure.Packaging(result.error))
            },
        )
    }

    /** The WASI sysroot and the wasm linker, when not installed. */
    private fun missingPackages(): List<String> {
        val wasi = wasi()
        return buildList {
            if (!File(wasi.sysroot, "lib/${WasiToolchain.TARGET}/libc.a").isFile) add(WasiToolchain.PACKAGE)
            if (!wasi.linker.exists()) add("lld")
        }
    }

    companion object {
        /**
         * The project as the web build sees it: a build folder of its own, so web and Android
         * objects never overwrite each other, the built-in build system, and Android's curses
         * libraries replaced by the web curses (see [WasiToolchain.webLinkerFlags]).
         */
        fun webProject(project: Project, wasi: WasiToolchain): Project = project.copy(
            buildRoot = File(project.buildDirectory, WebExporter.OUTPUT_FOLDER),
            config = project.config.copy(
                buildSystem = BuildSystemKind.SINGLE,
                linkerFlags = wasi.webLinkerFlags(project.config.linkerFlags),
            ),
        )
    }
}
