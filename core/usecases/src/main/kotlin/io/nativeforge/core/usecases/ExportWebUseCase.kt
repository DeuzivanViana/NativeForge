package io.nativeforge.core.usecases

import io.nativeforge.core.build.diagnostics.BuildFailureLog
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildProgress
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
    /** Progress of the download and install of the WASI sysroot, the linker or Python. */
    data class Installing(val event: InstallEvent) : WebExportEvent

    /** The project is being built; sent again as the build advances. */
    data class Compiling(val progress: BuildProgress) : WebExportEvent

    /** The page and [fileName], its zip, are being written. */
    data class Packaging(val fileName: String) : WebExportEvent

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
 * page and a zip (see [WebExporter]). Cython modules (`.pyx`) are compiled too, and the page
 * then contains Python (see [WasiToolchain.webPython]).
 *
 * @param wasi the WASI toolchain, created when first needed.
 * @param licenseNotices the notices for a page with these packages (see [ExportLicenses.forWeb]).
 * @param packageWeb packages the module, normally [WebExporter.export].
 */
class ExportWebUseCase(
    private val toolchain: Toolchain,
    private val wasi: () -> WasiToolchain,
    private val packages: ProjectPackages,
    private val isTrusted: (Project) -> Boolean,
    private val runBuild: (BuildRequest) -> Flow<BuildEvent>,
    private val licenseNotices: (List<String>, String) -> String,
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
        val sources = withContext(dispatchers.io) {
            runCatching { SourceFiles.collectSources(project.sourceDirectory) }.getOrDefault(emptyList())
        }
        val cythonModules = withContext(dispatchers.io) {
            runCatching { SourceFiles.collectFiles(project.sourceDirectory) { it.extension == WasiToolchain.CYTHON_EXTENSION } }.getOrDefault(emptyList())
        }
        val usesPython = withContext(dispatchers.io) { wasi().usesPython(cythonModules, sources) }
        if (usesPython) packages.updateBundled()
        val missing = missingPackages() + if (usesPython) missingPythonPackages(cythonModules.isNotEmpty()) else emptyList()
        if (missing.isNotEmpty()) {
            var failure: NfError? = null
            packages.install(missing).collect { event ->
                if (event is InstallEvent.Failed) failure = event.error else emit(WebExportEvent.Installing(event))
            }
            failure?.let {
                emit(WebExportEvent.Failed(WebExportFailure.Packages(it)))
                return@flow
            }
        }

        val wasi = wasi()
        var progress = BuildProgress()
        emit(WebExportEvent.Compiling(progress))
        val dependencies = withContext(dispatchers.io) {
            runCatching {
                val libraries = wasi.webDependencies(packages.nativeDependencies(project.config.packages), sources)
                if (usesPython) libraries + python(wasi, project, cythonModules, sources) else libraries
            }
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
            val next = progress.after(event)
            if (next != progress) emit(WebExportEvent.Compiling(next))
            progress = next
        }
        val artifact = finished?.result?.takeIf { it.success }?.artifact
        if (artifact == null) {
            emit(WebExportEvent.Failed(WebExportFailure.Build(log.summary(), missingLibrary = log.undefinedSymbols.isNotEmpty())))
            return@flow
        }

        val name = WebExporter.fileName(project.name)
        val zip = File(outputDirectory, "$name-web.zip")
        emit(WebExportEvent.Packaging(zip.name))
        val result = withContext(dispatchers.io) {
            packageWeb(
                WebExportRequest(
                    wasm = artifact.file,
                    title = settings.appName,
                    programName = name,
                    arguments = project.config.runArguments,
                    assetsDirectory = File(project.root, ApkExporter.BUNDLED_ASSETS_DIR).takeIf { settings.bundleAssets && it.isDirectory },
                    licenseNotices = licenseNotices(request.dependencies.map { it.name }, settings.appName),
                    outputDirectory = File(outputDirectory, "${WebExporter.OUTPUT_FOLDER}/$name"),
                    outputZip = zip,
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

    /**
     * Python for WebAssembly, and Cython with the Python that runs it when there are `.pyx`
     * files. Installed without asking, like the project's packages when it is built.
     */
    private fun missingPythonPackages(cython: Boolean): List<String> = buildList {
        add(WasiToolchain.PYTHON_PACKAGE)
        if (cython) add(WasiToolchain.CYTHON_PACKAGE)
    }.filterNot(packages::isInstalled) + if (cython && !toolchain.python.exists()) listOf("python") else emptyList()

    private fun python(wasi: WasiToolchain, project: Project, modules: List<File>, sources: List<File>) = wasi.webPython(
        runtime = packages.nativeDependencies(listOf(WasiToolchain.PYTHON_PACKAGE)).first { it.name == WasiToolchain.PYTHON_PACKAGE },
        cython = packages.nativeDependencies(listOf(WasiToolchain.CYTHON_PACKAGE)).firstNotNullOfOrNull { it.tools["cython"] },
        sourceDirectory = project.sourceDirectory,
        modules = modules,
        sources = sources,
    )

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
