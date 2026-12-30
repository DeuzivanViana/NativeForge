package io.nativeforge.app.ui.export

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.os.SystemClock
import androidx.annotation.StringRes
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.nativeforge.app.R
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.app.signing.KeystorePasswords
import io.nativeforge.app.signing.PasswordRequiredException
import io.nativeforge.app.signing.SavedKeystore
import io.nativeforge.app.signing.SigningKeyRepository
import io.nativeforge.app.ui.progress.InstallNarrator
import io.nativeforge.app.ui.progress.TaskStatus
import io.nativeforge.core.build.model.BuildProgress
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.Logger
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.ExportValidator
import io.nativeforge.core.export.signing.DistinguishedName
import io.nativeforge.core.export.signing.KeystoreAlias
import io.nativeforge.core.export.signing.KeystoreException
import io.nativeforge.core.export.signing.Keystores
import io.nativeforge.core.export.signing.SigningKeyStore
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.ProjectRepository
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.usecases.AppExportEvent
import io.nativeforge.core.usecases.AppExportFailure
import io.nativeforge.core.usecases.ExportAppUseCase
import io.nativeforge.core.usecases.ExportStudioUseCase
import io.nativeforge.core.usecases.ExportWebUseCase
import io.nativeforge.core.usecases.StudioExport
import io.nativeforge.core.usecases.WebExportCheck
import io.nativeforge.core.usecases.WebExportEvent
import io.nativeforge.core.usecases.WebExportFailure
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
    data class Working(val task: TaskStatus) : ExportStatus

    /** [seconds] the export took. [unalignedLibraries], [licenses]: see [AppExportEvent.Done]. */
    data class Done(
        val apk: File,
        val seconds: Double,
        val unalignedLibraries: List<String> = emptyList(),
        val licenses: File? = null,
    ) : ExportStatus
    data class Failed(val message: String) : ExportStatus
}

data class ExportUiState(
    val project: Project? = null,
    val settings: ExportSettings? = null,
    /** Program arguments, space separated (stored in the project, used by IDE runs too). */
    val arguments: String = "",
    /** Files in the project's assets/ folder. */
    val assetCount: Int = 0,
    /**
     * The launcher icon's foreground layer exactly as the export writes it (432 px, the
     * template's own default when the project has no usable custom icon), or null while loading.
     */
    val iconLayer: ByteArray? = null,
    val problems: List<String> = emptyList(),
    /** Libraries whose license can set terms for the whole app (GPL, LGPL, Slint). */
    val copyleftPackages: List<String> = emptyList(),
    val status: ExportStatus = ExportStatus.Idle,
    /** Keystores saved in the IDE. */
    val keystores: List<SavedKeystore> = emptyList(),
    /** Set when the chosen key's password must be typed before exporting. */
    val passwordPrompt: SavedKeystore? = null,
    /** A keystore file being imported: its bytes and the keys found in it once unlocked. */
    val pendingImport: PendingImport? = null,
    /** Short message about key management (created, imported, backed up...). */
    val keyMessage: String? = null,
    /** An exported file being copied to where the user chose. */
    val saving: TaskStatus? = null,
    /** How that copy ended. */
    val saveMessage: String? = null,
    /** ABI the program is built for (this device's). */
    val abi: String = "",
    /** Web (WebAssembly) export: [ExportStatus.Done] holds the zip. */
    val webStatus: ExportStatus = ExportStatus.Idle,
    /** The exported page (`index.html`), for the in-app preview. */
    val webPage: File? = null,
    /** Set while asking to download the WASI sysroot; the download size when the package list knows it. */
    val webDownloadPrompt: WebDownloadPrompt? = null,
    /** Android Studio project export: [ExportStatus.Done] holds the zip. */
    val studioStatus: ExportStatus = ExportStatus.Idle,
    /** The exported Android Studio project, for what to say about it. */
    val studioExport: StudioExport? = null,
)

class WebDownloadPrompt(val sizeBytes: Long?)

/**
 * What an app export takes from the IDE itself: the ABI its programs are built for, the runtime
 * template (copied out of the IDE's APK when first needed) and the folder exports are written to.
 */
class ExportRuntime(
    val abi: Abi,
    val templateApk: () -> File,
    val bundleSkeleton: () -> File,
    val studioTemplate: () -> File,
    val outputDirectory: () -> File,
)

/** A picked keystore file waiting for its password and alias. */
class PendingImport(val bytes: ByteArray, val fileName: String, val aliases: List<KeystoreAlias>? = null)

/**
 * The Export screen: export settings, signing keys, and the APK/AAB, web and Android Studio exports, whose
 * steps are [ExportAppUseCase]'s, [ExportWebUseCase]'s and [ExportStudioUseCase]'s
 * ([appExport], [webExport], [studioExport]).
 *
 * Gets only what it uses (see `exportViewModel` in `di/ViewModelFactories.kt`).
 *
 * @param keys keystores saved in the IDE; [defaultKey] signs when the project names none.
 * @param copyleftPackages the project's libraries whose license can set terms for the whole app.
 * @param runtime where the exported app's template and the exports go.
 */
class ExportViewModel(
    projectName: String,
    private val projects: ProjectRepository,
    private val keys: SigningKeyRepository,
    private val defaultKey: SigningKeyStore,
    private val appExport: ExportAppUseCase,
    private val webExport: ExportWebUseCase,
    private val studioExport: ExportStudioUseCase,
    private val copyleftPackages: (Project) -> List<String>,
    private val runtime: ExportRuntime,
    private val strings: AppStrings,
    private val logger: Logger,
    private val dispatchers: DispatcherProvider,
) : ViewModel() {
    private val _state = MutableStateFlow(ExportUiState(abi = runtime.abi.androidName))
    val state: StateFlow<ExportUiState> = _state.asStateFlow()
    private var saveJob: Job? = null
    private var iconJob: Job? = null

    init {
        viewModelScope.launch { keys.keystores.collect { list -> _state.update { it.copy(keystores = list) } } }
        viewModelScope.launch {
            val project = projects.open(projectName).getOrNull()
            // The form first; what must be read from many files follows.
            _state.update {
                it.copy(
                    project = project,
                    settings = project?.config?.export,
                    arguments = project?.config?.runArguments?.joinToString(" ").orEmpty(),
                )
            }
            refreshIconPreview()
            if (project == null) return@launch
            val assets = withContext(dispatchers.io) { assetCount(project) }
            val copyleft = withContext(dispatchers.io) { copyleftPackages(project) }
            _state.update { it.copy(assetCount = assets, copyleftPackages = copyleft) }
        }
    }

    fun update(transform: (ExportSettings) -> ExportSettings) {
        val previous = _state.value.settings ?: return
        val settings = transform(previous)
        _state.update { it.copy(settings = settings, problems = ExportValidator.validate(settings)) }
        scheduleSave()
        if (settings.iconPath != previous.iconPath || settings.iconFill != previous.iconFill) refreshIconPreview()
    }

    fun setArguments(text: String) {
        _state.update { it.copy(arguments = text) }
        scheduleSave()
    }

    /** Copies the picked image into the project as icon.png (at most 512 px) and uses it as the launcher icon. */
    fun importIcon(open: () -> InputStream?) {
        val project = _state.value.project ?: return
        viewModelScope.launch {
            val saved = withContext(dispatchers.io) {
                runCatching {
                    val source = decodeSampled(open, ICON_SOURCE_MAX.toInt()) ?: error(strings.get(R.string.export_not_an_image))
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
                // The path may not change (a second image replaces icon.png), so redraw anyway.
                refreshIconPreview()
            } else {
                _state.update { it.copy(status = ExportStatus.Failed(strings.get(R.string.export_icon_failed, saved.exceptionOrNull()?.message))) }
            }
        }
    }

    fun clearIcon() = update { it.copy(iconPath = null) }

    /** The icon file, when the project has a custom one. */
    private fun iconFile(): File? {
        val project = _state.value.project ?: return null
        return _state.value.settings?.iconPath
            ?.let { io.nativeforge.core.common.SafeFiles.resolveInside(project.root, it) }
            ?.takeIf { it.isFile && !io.nativeforge.core.common.SafeFiles.isSymlink(it) }
    }

    /**
     * Redraws [ExportUiState.iconLayer] the same way an export picks the icon: the custom
     * image made into a foreground layer, or, when there is none or it cannot be decoded,
     * the runtime template's own foreground (the export then leaves that entry unchanged).
     */
    private fun refreshIconPreview() {
        val fill = _state.value.settings?.iconFill ?: return
        iconJob?.cancel()
        iconJob = viewModelScope.launch {
            val layer = withContext(dispatchers.io) {
                runCatching { iconFile()?.let { iconForeground(it, fill) } }
                    .onFailure { logger.warn(TAG, "Icon preview failed", it) }
                    .getOrNull()
                    ?: runCatching { ApkExporter.defaultIconForeground(runtime.templateApk()) }.getOrNull()
            }
            _state.update { it.copy(iconLayer = layer) }
        }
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
        // A cancelled one still counts until the step it was in has ended.
        if (exportJob?.isCompleted == false) return
        // Shown before anything else: opening the key, saving and checking the libraries can take
        // seconds, and the first export also makes the key.
        val report = ExportReport()
        _state.update { it.copy(status = report.working(strings.get(R.string.progress_opening_key)), saveMessage = null) }
        exportJob = viewModelScope.launch {
            reportingErrors({ message -> _state.update { it.copy(status = ExportStatus.Failed(message)) } }) {
                // Open the key first, so a wrong password does not cost a build.
                val signingKey = try {
                    withContext(dispatchers.io) {
                        val id = settings.signingKeyId
                        if (id == null) {
                            defaultKey.loadOrCreate()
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
                            status = ExportStatus.Failed(e.message ?: strings.get(R.string.export_key_open_failed)),
                        )
                    }
                    return@launch
                }
                _state.update { it.copy(passwordPrompt = null) }
                saveJob?.cancel()
                val current = save() ?: project
                val outputDirectory = withContext(dispatchers.io) { runtime.outputDirectory() }
                val input = ExportAppUseCase.Input(
                    project = current,
                    settings = settings,
                    signingKey = signingKey,
                    abi = runtime.abi,
                    templateApk = runtime.templateApk,
                    bundleSkeleton = runtime.bundleSkeleton,
                    outputDirectory = outputDirectory,
                    iconForeground = { iconFile()?.let { iconForeground(it, settings.iconFill) } },
                )
                appExport.export(input).collect { event -> _state.update { it.copy(status = report.statusOf(event, settings)) } }
                // The export may have been what installed the libraries, and so their licenses.
                val copyleft = withContext(dispatchers.io) { copyleftPackages(current) }
                _state.update { it.copy(copyleftPackages = copyleft) }
            }
        }
    }

    private var exportJob: Job? = null

    /** Stops the app export. Packaging and signing cannot stop half-way: that step ends first. */
    fun cancelExport() = cancel(exportJob) { status -> _state.update { it.copy(status = status) } }

    /** Stops the web export (see [cancelExport]). */
    fun cancelWebExport() = cancel(webJob) { status -> _state.update { it.copy(webStatus = status) } }

    private fun cancel(running: Job?, show: (ExportStatus) -> Unit) {
        val job = running?.takeIf { it.isActive } ?: return
        show(ExportStatus.Working(TaskStatus(strings.get(R.string.progress_cancelling))))
        job.cancel()
        viewModelScope.launch {
            job.join()
            show(ExportStatus.Idle)
        }
    }

    /** What the screen shows for the steps of one export, which began when this was made. */
    private inner class ExportReport {
        private val startedAt = SystemClock.elapsedRealtime()
        private val installs = InstallNarrator(strings, startedAt)
        private val seconds get() = (SystemClock.elapsedRealtime() - startedAt) / 1000.0

        fun working(title: String, detail: String? = null, progress: Float? = null) =
            ExportStatus.Working(TaskStatus(title, detail, progress, startedAt))

        fun statusOf(event: AppExportEvent, settings: ExportSettings): ExportStatus = when (event) {
            AppExportEvent.CheckingLibraries -> working(strings.get(R.string.progress_checking_libraries))
            is AppExportEvent.Installing -> installing(event.event)
            is AppExportEvent.Building ->
                building(if (settings.releaseBuild) R.string.export_building_release else R.string.export_building_debug, event.progress)
            is AppExportEvent.Packaging -> working(
                strings.get(if (event.bundle) R.string.export_packaging_bundle else R.string.export_packaging),
                strings.get(R.string.progress_file_and_abi, event.fileName, runtime.abi.androidName),
            )
            is AppExportEvent.Done -> ExportStatus.Done(event.file, seconds, event.unalignedLibraries, event.licenses)
            is AppExportEvent.Failed -> ExportStatus.Failed(
                when (val reason = event.reason) {
                    AppExportFailure.Untrusted -> ProjectTrust.UNTRUSTED_MESSAGE
                    is AppExportFailure.Packages -> reason.error.message
                    is AppExportFailure.Build ->
                        if (reason.summary.isBlank()) strings.get(R.string.export_build_failed)
                        else strings.get(R.string.export_build_failed_errors) + "\n" + reason.summary
                    is AppExportFailure.Packaging -> reason.error.message
                },
            )
        }

        fun statusOf(event: WebExportEvent): ExportStatus = when (event) {
            is WebExportEvent.Installing -> installing(event.event)
            is WebExportEvent.Compiling -> building(R.string.export_web_compiling, event.progress)
            is WebExportEvent.Packaging -> working(strings.get(R.string.export_web_packaging), event.fileName)
            is WebExportEvent.Done -> ExportStatus.Done(event.export.zip, seconds)
            is WebExportEvent.Failed -> ExportStatus.Failed(
                when (val reason = event.reason) {
                    is WebExportFailure.Packages -> reason.error.message
                    is WebExportFailure.Prepare -> strings.get(R.string.export_web_prepare_failed, reason.message)
                    is WebExportFailure.Build -> {
                        val hint = if (reason.missingLibrary) "\n\n" + strings.get(R.string.web_missing_library) else ""
                        (strings.get(R.string.export_web_build_failed) + "\n" + reason.summary).trim() + hint
                    }
                    is WebExportFailure.Packaging -> reason.error.message
                },
            )
        }

        /** An install that ended is followed by the export's own next event: until then, the libraries are checked. */
        private fun installing(event: InstallEvent) =
            installs.after(event)?.let(ExportStatus::Working) ?: working(strings.get(R.string.progress_checking_libraries))

        private fun building(@StringRes title: Int, progress: BuildProgress) =
            working(strings.get(title), progress.current ?: strings.get(R.string.progress_planning_build), progress.fraction)
    }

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
            logger.error(TAG, "Export failed", e)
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
        if (webJob?.isCompleted == false) return
        when (val check = webExport.check(project)) {
            WebExportCheck.NotConsole -> return webFailed(strings.get(R.string.web_console_only))
            WebExportCheck.Untrusted -> return webFailed(ProjectTrust.UNTRUSTED_MESSAGE)
            WebExportCheck.NoToolchain -> return webFailed(strings.get(R.string.export_web_needs_toolchain))
            is WebExportCheck.NeedsDownload -> if (!downloadAccepted) {
                return _state.update { it.copy(webDownloadPrompt = WebDownloadPrompt(check.sizeBytes)) }
            }
            WebExportCheck.Ready -> Unit
        }
        val report = ExportReport()
        _state.update {
            it.copy(
                webDownloadPrompt = null,
                webPage = null,
                saveMessage = null,
                webStatus = report.working(strings.get(R.string.progress_checking_web)),
            )
        }
        webJob = viewModelScope.launch {
            reportingErrors(::webFailed) {
                saveJob?.cancel()
                val current = save() ?: project
                val outputDirectory = withContext(dispatchers.io) { runtime.outputDirectory() }
                webExport.export(current, settings, outputDirectory).collect { event ->
                    _state.update {
                        it.copy(webStatus = report.statusOf(event), webPage = (event as? WebExportEvent.Done)?.export?.page)
                    }
                }
            }
        }
    }

    private var studioJob: Job? = null

    /** Writes the project as a Gradle project for Android Studio: nothing is built or downloaded here. */
    fun exportStudio() {
        val project = _state.value.project ?: return
        val settings = _state.value.settings ?: return
        val problems = ExportValidator.validate(settings)
        if (problems.isNotEmpty()) return _state.update { it.copy(problems = problems) }
        if (studioJob?.isCompleted == false) return
        val startedAt = SystemClock.elapsedRealtime()
        _state.update {
            it.copy(
                studioStatus = ExportStatus.Working(TaskStatus(strings.get(R.string.export_studio_packaging), startedAt = startedAt)),
                studioExport = null,
                saveMessage = null,
            )
        }
        studioJob = viewModelScope.launch {
            reportingErrors(::studioFailed) {
                saveJob?.cancel()
                val current = save() ?: project
                val outputDirectory = withContext(dispatchers.io) { runtime.outputDirectory() }
                val icon = { iconFile()?.let { iconForeground(it, settings.iconFill) } }
                when (val result = studioExport.export(current, settings, runtime.studioTemplate, outputDirectory, icon)) {
                    is Outcome.Success -> _state.update {
                        val seconds = (SystemClock.elapsedRealtime() - startedAt) / 1000.0
                        it.copy(studioStatus = ExportStatus.Done(result.value.zip, seconds), studioExport = result.value)
                    }
                    is Outcome.Failure -> studioFailed(result.error.message)
                }
            }
        }
    }

    /** Stops the Android Studio export (see [cancelExport]). */
    fun cancelStudioExport() = cancel(studioJob) { status -> _state.update { it.copy(studioStatus = status) } }

    private fun studioFailed(message: String) = _state.update { it.copy(studioStatus = ExportStatus.Failed(message)) }

    private fun webFailed(message: String) = _state.update { it.copy(webStatus = ExportStatus.Failed(message)) }

    fun dismissWebDownload() = _state.update { it.copy(webDownloadPrompt = null) }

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
        _state.update { it.copy(keyMessage = strings.get(R.string.export_key_created, entry.name)) }
    }

    fun startImport(bytes: ByteArray, fileName: String) {
        val type = runCatching { Keystores.detectType(bytes) }
        if (type.getOrNull() == null) {
            val message = type.exceptionOrNull()?.message ?: strings.get(R.string.export_not_a_keystore)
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
            if (aliases.isEmpty()) throw KeystoreException(strings.get(R.string.export_keystore_no_keys))
            _state.update { it.copy(pendingImport = PendingImport(pending.bytes, pending.fileName, aliases)) }
        }
    }

    /** Step 2: save the chosen key and select it. */
    suspend fun finishImport(name: String, alias: String, passwords: KeystorePasswords, remember: Boolean): String? {
        val pending = _state.value.pendingImport ?: return null
        return keyAction {
            val entry = keys.import(name, pending.bytes, alias, passwords, remember)
            selectKey(entry.id)
            _state.update { it.copy(pendingImport = null, keyMessage = strings.get(R.string.export_key_imported, entry.name)) }
        }
    }

    fun backUpKey(id: String, open: () -> java.io.OutputStream?) {
        viewModelScope.launch {
            val error = keyAction { open()?.use { keys.backUp(id, it) } ?: error(strings.get(R.string.common_write_failed)) }
            _state.update { it.copy(keyMessage = error ?: strings.get(R.string.export_key_saved)) }
        }
    }

    fun forgetPasswords(id: String) {
        viewModelScope.launch { keyAction { keys.forgetPasswords(id) }?.let(::showKeyError) }
    }

    /** Off the main thread, and a full disk is a message: an exception here would end the app. */
    fun deleteKey(id: String) {
        viewModelScope.launch {
            val error = keyAction { keys.delete(id) }
            if (error != null) showKeyError(error)
            else if (_state.value.settings?.signingKeyId == id) selectKey(null)
        }
    }

    private fun showKeyError(message: String) = _state.update { it.copy(keyMessage = message) }

    fun keyFileName(entry: SavedKeystore) = keys.fileName(entry)

    /** Copies the exported file to a document the user picked (Downloads, Drive...). */
    fun saveCopy(file: File, open: () -> java.io.OutputStream?) {
        _state.update {
            it.copy(
                saving = TaskStatus(strings.get(R.string.progress_saving_file, file.name), startedAt = SystemClock.elapsedRealtime()),
                saveMessage = null,
            )
        }
        viewModelScope.launch {
            val result = withContext(dispatchers.io) { runCatching { open()?.use { out -> file.inputStream().use { it.copyTo(out) } } ?: error(strings.get(R.string.common_write_failed)) } }
            _state.update {
                it.copy(
                    saving = null,
                    saveMessage = if (result.isSuccess) strings.get(R.string.export_saved_file, file.name)
                    else strings.get(R.string.export_save_failed, result.exceptionOrNull()?.message),
                )
            }
        }
    }

    private suspend fun keyAction(block: () -> Unit): String? = withContext(dispatchers.io) {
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
        val base = projects.reload(project).getOrNull() ?: project
        val saved = projects.saveConfig(base, base.config.copy(export = settings, runArguments = arguments))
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
        // Bounds-only decoding always returns null; the sizes land in [bounds].
        (open() ?: return null).use { BitmapFactory.decodeStream(it, null, bounds) }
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
