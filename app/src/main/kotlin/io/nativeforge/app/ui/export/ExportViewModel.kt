package io.nativeforge.app.ui.export

import io.nativeforge.app.R
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.nativeforge.app.di.AppContainer
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.common.Outcome
import io.nativeforge.app.signing.KeystorePasswords
import io.nativeforge.app.signing.PasswordRequiredException
import io.nativeforge.app.signing.SavedKeystore
import io.nativeforge.core.export.AbiBinaries
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.signing.DistinguishedName
import io.nativeforge.core.export.signing.KeystoreAlias
import io.nativeforge.core.export.signing.KeystoreException
import io.nativeforge.core.export.signing.Keystores
import io.nativeforge.core.export.ExportRequest
import io.nativeforge.core.export.ExportValidator
import io.nativeforge.core.build.diagnostics.BuildFailureLog
import io.nativeforge.core.export.web.WebExportRequest
import io.nativeforge.core.export.web.WebExporter
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.model.SourceFiles
import io.nativeforge.core.toolchain.WasiToolchain
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream

sealed interface ExportStatus {
    data object Idle : ExportStatus
    data class Working(val step: String) : ExportStatus
    data class Done(val apk: File) : ExportStatus
    data class Failed(val message: String) : ExportStatus
}

data class ExportUiState(
    val project: Project? = null,
    val settings: ExportSettings? = null,
    /** Program arguments, space separated (stored in the project, used by IDE runs too). */
    val arguments: String = "",
    /** Files in the project's assets/ folder. */
    val assetCount: Int = 0,
    /** Changes whenever the icon file changes, so previews reload. */
    val iconVersion: Int = 0,
    val problems: List<String> = emptyList(),
    val status: ExportStatus = ExportStatus.Idle,
    /** Keystores saved in the IDE. */
    val keystores: List<SavedKeystore> = emptyList(),
    /** Set when the chosen key's password must be typed before exporting. */
    val passwordPrompt: SavedKeystore? = null,
    /** A keystore file being imported: its bytes and the keys found in it once unlocked. */
    val pendingImport: PendingImport? = null,
    /** Short message about key management (created, imported, backed up...). */
    val keyMessage: String? = null,
    /** ABI the program is built for (this device's). */
    val abi: String = "",
    /** Web (WebAssembly) export: [ExportStatus.Done] holds the zip. */
    val webStatus: ExportStatus = ExportStatus.Idle,
    /** The exported page (`index.html`), for the in-app preview. */
    val webPage: File? = null,
    /** Set while asking to download the WASI sysroot; the download size when the package list knows it. */
    val webDownloadPrompt: WebDownloadPrompt? = null,
)

class WebDownloadPrompt(val sizeBytes: Long?)

/** A picked keystore file waiting for its password and alias. */
class PendingImport(val bytes: ByteArray, val fileName: String, val aliases: List<KeystoreAlias>? = null)

class ExportViewModel(private val container: AppContainer, projectName: String) : ViewModel() {
    private val _state = MutableStateFlow(ExportUiState(abi = container.abi.androidName))
    val state: StateFlow<ExportUiState> = _state.asStateFlow()
    private var saveJob: Job? = null

    private val keys = container.signingKeys

    init {
        viewModelScope.launch { keys.keystores.collect { list -> _state.update { it.copy(keystores = list) } } }
        viewModelScope.launch {
            val project = container.projectRepository.open(projectName).getOrNull()
            val assets = project?.let { assetCount(it) } ?: 0
            _state.update {
                it.copy(
                    project = project,
                    settings = project?.config?.export,
                    arguments = project?.config?.runArguments?.joinToString(" ").orEmpty(),
                    assetCount = assets,
                )
            }
        }
    }

    fun update(transform: (ExportSettings) -> ExportSettings) {
        val settings = _state.value.settings?.let(transform) ?: return
        _state.update { it.copy(settings = settings, problems = ExportValidator.validate(settings)) }
        scheduleSave()
    }

    fun setArguments(text: String) {
        _state.update { it.copy(arguments = text) }
        scheduleSave()
    }

    /** Copies the picked image into the project as icon.png (at most 512 px) and uses it as the launcher icon. */
    fun importIcon(open: () -> InputStream?) {
        val project = _state.value.project ?: return
        viewModelScope.launch {
            val saved = withContext(container.dispatchers.io) {
                runCatching {
                    val source = decodeSampled(open, ICON_SOURCE_MAX.toInt()) ?: error(container.strings.get(R.string.export_not_an_image))
                    val scale = minOf(1f, ICON_SOURCE_MAX / maxOf(source.width, source.height).toFloat())
                    val bitmap = if (scale < 1f) {
                        Bitmap.createScaledBitmap(source, (source.width * scale).toInt(), (source.height * scale).toInt(), true)
                    } else {
                        source
                    }
                    File(project.root, ICON_FILE).outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
                }
            }
            if (saved.isSuccess) {
                update { it.copy(iconPath = ICON_FILE) }
                _state.update { it.copy(iconVersion = it.iconVersion + 1) }
            } else {
                _state.update { it.copy(status = ExportStatus.Failed(container.strings.get(R.string.export_icon_failed, saved.exceptionOrNull()?.message))) }
            }
        }
    }

    fun clearIcon() = update { it.copy(iconPath = null) }

    /** The icon file, when the project has a custom one. */
    fun iconFile(): File? {
        val project = _state.value.project ?: return null
        return _state.value.settings?.iconPath
            ?.let { io.nativeforge.core.common.SafeFiles.resolveInside(project.root, it) }
            ?.takeIf { it.isFile && !io.nativeforge.core.common.SafeFiles.isSymlink(it) }
    }

    /**
     * Builds, then assembles and signs the APK or bundle. [passwords] come from the password
     * dialog when the chosen key's passwords are not saved; [remember] saves them.
     */
    fun export(passwords: KeystorePasswords? = null, remember: Boolean = false) {
        val project = _state.value.project ?: return
        val settings = _state.value.settings ?: return
        val problems = ExportValidator.validate(settings)
        if (problems.isNotEmpty()) return _state.update { it.copy(problems = problems) }

        // One export at a time: a second tap would build into the same folder and write the same file.
        if (exportJob?.isActive == true) return
        exportJob = viewModelScope.launch {
            reportingErrors({ message -> _state.update { it.copy(status = ExportStatus.Failed(message)) } }) {
                // Open the key first, so a wrong password does not cost a build.
                val signingKey = try {
                    withContext(container.dispatchers.io) {
                        val id = settings.signingKeyId
                        if (id == null) {
                            container.signingKeyStore.loadOrCreate()
                        } else {
                            keys.load(id, passwords).also { if (passwords != null && remember) keys.rememberPasswords(id, passwords) }
                        }
                    }
                } catch (e: PasswordRequiredException) {
                    _state.update { it.copy(passwordPrompt = e.keystore, status = ExportStatus.Idle) }
                    return@launch
                } catch (e: KeystoreException) {
                    val entry = keys.find(settings.signingKeyId)
                    // Saved passwords that no longer work (or a typo in the dialog): ask again.
                    _state.update {
                        it.copy(
                            passwordPrompt = entry,
                            status = ExportStatus.Failed(e.message ?: container.strings.get(R.string.export_key_open_failed)),
                        )
                    }
                    return@launch
                }
                _state.update { it.copy(passwordPrompt = null) }
                if (!container.projectTrust.isTrusted(project.root)) {
                    _state.update { it.copy(status = ExportStatus.Failed(ProjectTrust.UNTRUSTED_MESSAGE)) }
                    return@launch
                }
                saveJob?.cancel()
                val current = save() ?: project
                val buildType = if (settings.releaseBuild) BuildType.RELEASE else BuildType.DEBUG

                // Like a build from the editor: without the project's packages, clang would quietly
                // use Termux's copies of the headers and libraries, which the app does not contain.
                if (!installProjectPackages(current.config.packages)) return@launch

                _state.update { it.copy(status = ExportStatus.Working(if (settings.releaseBuild) container.strings.get(R.string.export_building_release) else container.strings.get(R.string.export_building_debug))) }
                val request = BuildRequest(
                    project = current,
                    toolchain = container.toolchain,
                    buildType = buildType,
                    dependencies = container.packageManager.nativeDependencies(current.config.packages),
                )
                var finished: BuildEvent.Finished? = null
                container.buildService.build(request).collect { if (it is BuildEvent.Finished) finished = it }
                val artifact = finished?.result?.artifact
                if (artifact == null) {
                    _state.update { it.copy(status = ExportStatus.Failed(container.strings.get(R.string.export_build_failed))) }
                    return@launch
                }

                _state.update { it.copy(status = ExportStatus.Working(if (settings.format == ExportSettings.Format.AAB) container.strings.get(R.string.export_packaging_bundle) else container.strings.get(R.string.export_packaging))) }
                val result = withContext(container.dispatchers.io) {
                    val icon = iconFile()?.let { iconForeground(it, settings.iconFill) }
                    val assets = File(current.root, ApkExporter.BUNDLED_ASSETS_DIR).takeIf { settings.bundleAssets && it.isDirectory }
                    val bundle = settings.format == ExportSettings.Format.AAB
                    container.apkExporter.export(
                        ExportRequest(
                            templateApk = container.runtimeTemplateApk(),
                            bundleSkeleton = if (bundle) container.runtimeBundleSkeleton() else null,
                            outputApk = File(container.exportsDirectory, "${settings.packageId}-${settings.versionName}.${settings.format.extension}"),
                            settings = settings,
                            binaries = listOf(AbiBinaries(container.abi, artifact.file, artifact.runtimeLibraries)),
                            runtime = current.config.runtime,
                            arguments = current.config.runArguments,
                            signingKey = signingKey,
                            iconForegroundPng = icon,
                            assetsDirectory = assets,
                        ),
                    )
                }
                _state.update {
                    it.copy(
                        status = when (result) {
                            is Outcome.Success -> ExportStatus.Done(result.value)
                            is Outcome.Failure -> ExportStatus.Failed(result.error.message)
                        },
                    )
                }
            }
        }
    }

    private var exportJob: Job? = null

    /**
     * Runs [block]; an unexpected error (the runtime template could not be copied, a full disk,
     * a damaged icon) ends in [fail] with its message instead of closing the app.
     */
    private inline fun reportingErrors(fail: (String) -> Unit, block: () -> Unit) {
        try {
            block()
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            container.logger.error(TAG, "Export failed", e)
            fail(e.message ?: e.javaClass.simpleName)
        }
    }

    private var webJob: Job? = null

    /**
     * Builds the project for `wasm32-wasip1` with every source in its source folder, then
     * packages it as a web page and a zip. The WASI sysroot is downloaded first, after
     * the user agreed ([downloadAccepted]), when it is not installed yet.
     */
    fun exportWeb(downloadAccepted: Boolean = false) {
        val project = _state.value.project ?: return
        val settings = _state.value.settings ?: return
        if (webJob?.isActive == true) return
        if (project.config.runtime != RuntimeKind.CONSOLE) {
            return _state.update { it.copy(webStatus = ExportStatus.Failed(container.strings.get(R.string.web_console_only))) }
        }
        if (!container.projectTrust.isTrusted(project.root)) {
            return _state.update { it.copy(webStatus = ExportStatus.Failed(ProjectTrust.UNTRUSTED_MESSAGE)) }
        }
        val wasi = container.wasiToolchain
        if (!container.toolchain.cCompiler.exists()) {
            return _state.update { it.copy(webStatus = ExportStatus.Failed(container.strings.get(R.string.export_web_needs_toolchain))) }
        }
        val packages = buildList {
            if (!java.io.File(wasi.sysroot, "lib/${WasiToolchain.TARGET}/libc.a").isFile) add(WasiToolchain.PACKAGE)
            if (!wasi.linker.exists()) add("lld")
        }
        if (packages.isNotEmpty() && !downloadAccepted) {
            val size = container.packageManager.catalog.value.firstOrNull { it.name == WasiToolchain.PACKAGE }?.sizeBytes
            return _state.update { it.copy(webDownloadPrompt = WebDownloadPrompt(size)) }
        }
        _state.update { it.copy(webDownloadPrompt = null, webPage = null) }
        webJob = viewModelScope.launch {
            reportingErrors({ message -> _state.update { it.copy(webStatus = ExportStatus.Failed(message)) } }) {
                if (packages.isNotEmpty() && !installWebPackages(packages)) return@launch
                saveJob?.cancel()
                val current = save() ?: project
                // A separate build folder, so web and Android objects never overwrite each other.
                // Android's curses libraries give way to the web curses (WasiToolchain.webCurses).
                val webProject = current.copy(
                    buildRoot = File(current.buildDirectory, WebExporter.OUTPUT_FOLDER),
                    config = current.config.copy(
                        buildSystem = BuildSystemKind.SINGLE,
                        linkerFlags = wasi.webLinkerFlags(current.config.linkerFlags),
                    ),
                )
                _state.update { it.copy(webStatus = ExportStatus.Working(container.strings.get(R.string.export_web_compiling))) }
                val dependencies = withContext(container.dispatchers.io) {
                    val sources = runCatching { SourceFiles.collectSources(current.sourceDirectory) }.getOrDefault(emptyList())
                    runCatching { wasi.webDependencies(container.packageManager.nativeDependencies(current.config.packages), sources) }
                }
                val request = BuildRequest(
                    project = webProject,
                    toolchain = wasi,
                    buildType = if (settings.releaseBuild) BuildType.RELEASE else BuildType.DEBUG,
                    dependencies = dependencies.getOrElse { error ->
                        _state.update { it.copy(webStatus = ExportStatus.Failed(container.strings.get(R.string.export_web_prepare_failed, error.message))) }
                        return@launch
                    },
                )
                var finished: BuildEvent.Finished? = null
                val log = BuildFailureLog()
                container.buildService.build(request).collect { event ->
                    if (event is BuildEvent.Finished) finished = event
                    log.add(event)
                }
                val artifact = finished?.result?.takeIf { it.success }?.artifact
                if (artifact == null) {
                    val hint = if (log.undefinedSymbols.isNotEmpty()) "\n\n" + container.strings.get(R.string.web_missing_library) else ""
                    _state.update { it.copy(webStatus = ExportStatus.Failed((container.strings.get(R.string.export_web_build_failed) + "\n" + log.summary()).trim() + hint)) }
                    return@launch
                }

                _state.update { it.copy(webStatus = ExportStatus.Working(container.strings.get(R.string.export_web_packaging))) }
                val name = WebExporter.fileName(current.name)
                val result = withContext(container.dispatchers.io) {
                    container.webExporter.export(
                        WebExportRequest(
                            wasm = artifact.file,
                            title = settings.appName,
                            programName = name,
                            arguments = current.config.runArguments,
                            assetsDirectory = File(current.root, ApkExporter.BUNDLED_ASSETS_DIR).takeIf { settings.bundleAssets && it.isDirectory },
                            outputDirectory = File(container.exportsDirectory, "${WebExporter.OUTPUT_FOLDER}/$name"),
                            outputZip = File(container.exportsDirectory, "$name-web.zip"),
                        ),
                    )
                }
                _state.update {
                    when (result) {
                        is Outcome.Success -> it.copy(webStatus = ExportStatus.Done(result.value.zip), webPage = result.value.page)
                        is Outcome.Failure -> it.copy(webStatus = ExportStatus.Failed(result.error.message))
                    }
                }
            }
        }
    }

    fun dismissWebDownload() = _state.update { it.copy(webDownloadPrompt = null) }

    /** Updates outdated bundled libraries and installs the project's missing packages; false (with a message) on failure. */
    private suspend fun installProjectPackages(names: List<String>): Boolean {
        container.updateBundledPackages()
        val missing = names.filterNot(container.packageManager::isInstalled)
        if (missing.isEmpty()) return true
        var ok = false
        container.packageManager.install(missing).collect { event ->
            when (event) {
                is InstallEvent.Extracting -> _state.update { it.copy(status = ExportStatus.Working(container.strings.get(R.string.build_log_installing, event.pkg.name))) }
                is InstallEvent.Failed -> _state.update { it.copy(status = ExportStatus.Failed(event.error.message)) }
                InstallEvent.Completed -> ok = true
                else -> Unit
            }
        }
        return ok
    }

    private suspend fun installWebPackages(names: List<String>): Boolean {
        var ok = false
        _state.update { it.copy(webStatus = ExportStatus.Working(container.strings.get(R.string.export_web_downloading))) }
        container.packageManager.install(names).collect { event ->
            when (event) {
                is InstallEvent.Extracting -> _state.update { it.copy(webStatus = ExportStatus.Working(container.strings.get(R.string.build_log_installing, event.pkg.name))) }
                is InstallEvent.Failed -> _state.update { it.copy(webStatus = ExportStatus.Failed(event.error.message)) }
                InstallEvent.Completed -> ok = true
                else -> Unit
            }
        }
        return ok
    }

    fun dismissPasswordPrompt() = _state.update { it.copy(passwordPrompt = null) }

    fun selectKey(id: String?) = update { it.copy(signingKeyId = id) }

    fun clearKeyMessage() = _state.update { it.copy(keyMessage = null) }

    /** Creates a keystore and selects it. Returns an error message, or null on success. */
    suspend fun createKey(
        name: String,
        alias: String,
        password: CharArray,
        owner: DistinguishedName,
        validityYears: Int,
        remember: Boolean,
    ): String? = keyAction {
        val entry = keys.create(name, alias, password, owner, validityYears, remember)
        selectKey(entry.id)
        _state.update { it.copy(keyMessage = container.strings.get(R.string.export_key_created, entry.name)) }
    }

    fun startImport(bytes: ByteArray, fileName: String) {
        val type = runCatching { Keystores.detectType(bytes) }
        if (type.getOrNull() == null) {
            val message = type.exceptionOrNull()?.message ?: container.strings.get(R.string.export_not_a_keystore)
            _state.update { it.copy(keyMessage = message) }
            return
        }
        _state.update { it.copy(pendingImport = PendingImport(bytes, fileName)) }
    }

    fun cancelImport() = _state.update { it.copy(pendingImport = null) }

    /** Step 1 of an import: unlock the file and list its keys. */
    suspend fun unlockImport(storePassword: CharArray): String? {
        val pending = _state.value.pendingImport ?: return null
        return keyAction {
            val aliases = keys.aliases(pending.bytes, storePassword)
            if (aliases.isEmpty()) throw KeystoreException(container.strings.get(R.string.export_keystore_no_keys))
            _state.update { it.copy(pendingImport = PendingImport(pending.bytes, pending.fileName, aliases)) }
        }
    }

    /** Step 2: save the chosen key and select it. */
    suspend fun finishImport(name: String, alias: String, passwords: KeystorePasswords, remember: Boolean): String? {
        val pending = _state.value.pendingImport ?: return null
        return keyAction {
            val entry = keys.import(name, pending.bytes, alias, passwords, remember)
            selectKey(entry.id)
            _state.update { it.copy(pendingImport = null, keyMessage = container.strings.get(R.string.export_key_imported, entry.name)) }
        }
    }

    fun backUpKey(id: String, open: () -> java.io.OutputStream?) {
        viewModelScope.launch {
            val error = keyAction { open()?.use { keys.backUp(id, it) } ?: error(container.strings.get(R.string.common_write_failed)) }
            _state.update { it.copy(keyMessage = error ?: container.strings.get(R.string.export_key_saved)) }
        }
    }

    fun forgetPasswords(id: String) = keys.forgetPasswords(id)

    fun deleteKey(id: String) {
        keys.delete(id)
        if (_state.value.settings?.signingKeyId == id) selectKey(null)
    }

    fun keyFileName(entry: SavedKeystore) = keys.fileName(entry)

    /** Copies the exported file to a document the user picked (Downloads, Drive...). */
    fun saveCopy(file: File, open: () -> java.io.OutputStream?) {
        viewModelScope.launch {
            val result = withContext(container.dispatchers.io) { runCatching { open()?.use { out -> file.inputStream().use { it.copyTo(out) } } ?: error(container.strings.get(R.string.common_write_failed)) } }
            _state.update { it.copy(keyMessage = if (result.isSuccess) container.strings.get(R.string.export_saved_file, file.name) else container.strings.get(R.string.export_save_failed, result.exceptionOrNull()?.message)) }
        }
    }

    private suspend fun keyAction(block: () -> Unit): String? = withContext(container.dispatchers.io) {
        try {
            block()
            null
        } catch (e: KeystoreException) {
            e.message
        } catch (e: Exception) {
            e.message ?: e.javaClass.simpleName
        }
    }

    private fun scheduleSave() {
        saveJob?.cancel()
        saveJob = viewModelScope.launch {
            delay(400)
            save()
        }
    }

    /** Writes the export settings and arguments to nativeforge.json. */
    private suspend fun save(): Project? {
        val state = _state.value
        val project = state.project ?: return null
        val settings = state.settings ?: return null
        val arguments = state.arguments.trim().split(Regex("\\s+")).filter { it.isNotEmpty() }
        // On top of nativeforge.json as it is now: fields edited by hand meanwhile are kept.
        val base = container.projectRepository.reload(project).getOrNull() ?: project
        val saved = container.projectRepository.saveConfig(base, base.config.copy(export = settings, runArguments = arguments))
        return saved.getOrNull()?.also { updated -> _state.update { it.copy(project = updated) } }
    }

    private fun assetCount(project: Project): Int =
        io.nativeforge.core.common.SafeFiles.regularFiles(File(project.root, ApkExporter.BUNDLED_ASSETS_DIR)).size

    /**
     * Adaptive icon foreground: 432 px (108 dp at xxxhdpi). With [fill] the image covers
     * the whole layer (the launcher's mask crops the corners); otherwise it fits inside
     * the 72 dp area that is always visible.
     */
    private fun iconForeground(file: File, fill: Boolean): ByteArray? {
        val source = decodeSampled({ file.inputStream() }, ICON_LAYER_PX) ?: return null
        val size = ICON_LAYER_PX
        val target = if (fill) size.toFloat() else size * 72f / 108f
        val scale = if (fill) {
            maxOf(target / source.width, target / source.height)
        } else {
            minOf(target / source.width, target / source.height)
        }
        val width = source.width * scale
        val height = source.height * scale
        val layer = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        Canvas(layer).drawBitmap(
            source,
            null,
            RectF((size - width) / 2, (size - height) / 2, (size + width) / 2, (size + height) / 2),
            Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG),
        )
        return ByteArrayOutputStream().also { layer.compress(Bitmap.CompressFormat.PNG, 100, it) }.toByteArray()
    }

    /**
     * Decodes the image from [open] (called twice: size, then pixels) at a power-of-two
     * fraction of its size that is still at least [minSide] px on its longer side. A camera
     * photo decoded whole takes 50 MB or more and can run the app out of memory.
     */
    private fun decodeSampled(open: () -> InputStream?, minSide: Int): Bitmap? {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        open()?.use { BitmapFactory.decodeStream(it, null, bounds) } ?: return null
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return null
        var sample = 1
        while (maxOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= minSide) sample *= 2
        val options = BitmapFactory.Options().apply { inSampleSize = sample }
        return open()?.use { BitmapFactory.decodeStream(it, null, options) }
    }

    override fun onCleared() {
        // Keep edits made just before leaving the screen.
        if (saveJob?.isActive == true) {
            saveJob?.cancel()
            kotlinx.coroutines.runBlocking { save() }
        }
    }

    private companion object {
        const val TAG = "Export"
        const val ICON_FILE = "icon.png"
        const val ICON_SOURCE_MAX = 512f
        const val ICON_LAYER_PX = 432
    }
}
