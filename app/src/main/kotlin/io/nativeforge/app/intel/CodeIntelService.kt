package io.nativeforge.app.intel

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.codeintel.ClangdFiles
import io.nativeforge.core.codeintel.ClangdSession
import io.nativeforge.core.codeintel.CodeIntelOptions
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.lsp.CompletionResult
import io.nativeforge.core.lsp.Location
import io.nativeforge.core.lsp.LspDiagnostic
import io.nativeforge.core.lsp.Position
import io.nativeforge.core.lsp.SignatureHelp
import io.nativeforge.core.lsp.WorkspaceEdit
import io.nativeforge.feature.editor.EditorIntelligence
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.future.await
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.io.File
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread

/** What the status bar shows about clangd. */
sealed interface IntelStatus {
    data object Off : IntelStatus
    data object Starting : IntelStatus
    data object Ready : IntelStatus
    data class Unavailable(val reason: String) : IntelStatus
}

/**
 * Runs clangd for one open project and exposes it to the editor. All calls are safe
 * when clangd is missing or crashed: the editor then falls back to word completion.
 *
 * clangd starts from [DispatcherProvider.background], so the process (and its worker threads)
 * runs below the UI's priority: parsing headers while the user types or a screen animates
 * no longer takes frames from the UI.
 */
class CodeIntelService(
    private val scope: CoroutineScope,
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
) : EditorIntelligence {

    @Volatile private var session: ClangdSession? = null
    private var request: BuildRequest? = null
    private var options = CodeIntelOptions()
    private var restarts = 0

    /** Bumped by every start and stop, so a clangd that finishes starting after a stop is shut down. */
    private val generation = AtomicInteger()
    private val pendingSync = ConcurrentHashMap<String, Job>()
    private val texts = ConcurrentHashMap<String, String>()

    private val _status = MutableStateFlow<IntelStatus>(IntelStatus.Off)
    val status: StateFlow<IntelStatus> = _status.asStateFlow()

    /** Live diagnostics per absolute file path. */
    private val _diagnostics = MutableStateFlow<Map<String, List<LspDiagnostic>>>(emptyMap())
    val diagnostics: StateFlow<Map<String, List<LspDiagnostic>>> = _diagnostics.asStateFlow()

    /**
     * Starts clangd for [request]. With [clearIndex], the project's background index is deleted
     * first (after the previous clangd exited), so every file is indexed again.
     */
    fun start(request: BuildRequest, options: CodeIntelOptions, clearIndex: Boolean = false) {
        this.request = request
        this.options = options
        if (!request.toolchain.clangd.isFile) {
            _status.value = IntelStatus.Unavailable("clangd not installed")
            return
        }
        _status.value = IntelStatus.Starting
        val myGeneration = generation.incrementAndGet()
        val previous = lastStop
        scope.launch(dispatchers.background) {
            if (clearIndex) {
                // The old clangd may still be writing index shards while it shuts down.
                previous?.join(STOP_WAIT_MS)
                if (generation.get() != myGeneration) return@launch
                ClangdFiles.clearIndex(request)
            }
            val started = runCatching { ClangdSession.start(request, options) }
            started.onSuccess { s ->
                // Stopped (or restarted) while clangd was starting, or the screen went away.
                if (generation.get() != myGeneration || !isActive) {
                    stopInBackground(s)
                    return@launch
                }
                // Only this clangd's diagnostics: a stopped one can still publish while it exits,
                // and its stale "file not found" errors would come back after a reanalysis.
                s.onDiagnostics = { file, list ->
                    if (generation.get() == myGeneration) _diagnostics.update { it + (file.path to list) }
                }
                session = s
                _status.value = IntelStatus.Ready
                // Re-open documents the editor already showed.
                texts.forEach { (path, text) -> runCatching { s.sync(File(path), text) } }
            }.onFailure {
                if (generation.get() != myGeneration) return@launch
                _status.value = IntelStatus.Unavailable(it.message?.lineSequence()?.firstOrNull() ?: "clangd failed")
            }
        }
    }

    /** Rewrites the compilation database, e.g. after CMake configured the project. */
    fun refreshDatabase() {
        val request = request ?: return
        scope.launch(dispatchers.io) { runCatching { ClangdFiles.writeDatabase(request) } }
    }

    private var hiddenStop: Job? = null
    private var stoppedWhileHidden = false

    /** [restart] asked for a fresh index while hidden: [appShown] clears it before starting. */
    private var clearIndexWhenShown = false

    /** The thread stopping the last clangd, so a fresh index is not written over by it. */
    @Volatile private var lastStop: Thread? = null

    /** Between [appHidden] and [appShown]: another screen or app is in front. */
    private var hidden = false

    /**
     * Starts clangd again with new build inputs, e.g. libraries that were just installed: it
     * rereads the compilation database and parses every open document (and the headers they
     * include) from scratch. Diagnostics of the old clangd are dropped; the new one publishes
     * them again for every open document. With [clearIndex] the background index is rebuilt too.
     * While [hidden], clangd is only stopped and [appShown] starts it with [request].
     */
    fun restart(request: BuildRequest, options: CodeIntelOptions, clearIndex: Boolean = false) {
        _diagnostics.value = emptyMap()
        if (!hidden) {
            stop()
            start(request, options, clearIndex)
            return
        }
        this.request = request
        this.options = options
        clearIndexWhenShown = clearIndexWhenShown || clearIndex
        hiddenStop?.cancel()
        hiddenStop = null
        shutdown()
        stoppedWhileHidden = true
    }

    /**
     * The app went to the background. If it stays there for [HIDDEN_STOP_DELAY_MS], clangd is
     * stopped, so its workers and background index don't take CPU and memory from a running
     * program or other apps. The open documents are kept and sent again by [appShown].
     */
    fun appHidden() {
        hidden = true
        if (hiddenStop?.isActive == true || stoppedWhileHidden) return
        hiddenStop = scope.launch {
            delay(HIDDEN_STOP_DELAY_MS)
            if (session != null || _status.value == IntelStatus.Starting) {
                stoppedWhileHidden = true
                shutdown()
            }
        }
    }

    /** Back in the foreground: restarts clangd when [appHidden] stopped it. */
    fun appShown() {
        hidden = false
        hiddenStop?.cancel()
        hiddenStop = null
        if (!stoppedWhileHidden) return
        stoppedWhileHidden = false
        val clearIndex = clearIndexWhenShown
        clearIndexWhenShown = false
        if (session == null && _status.value != IntelStatus.Starting) request?.let { start(it, options, clearIndex) }
    }

    fun stop() {
        hiddenStop?.cancel()
        hiddenStop = null
        stoppedWhileHidden = false
        shutdown()
    }

    private fun shutdown() {
        generation.incrementAndGet()
        pendingSync.values.forEach { it.cancel() }
        pendingSync.clear()
        val current = session
        session = null
        _status.value = IntelStatus.Off
        if (current != null) stopInBackground(current)
    }

    /**
     * Shuts clangd down off the main thread. Not on [scope]: [stop] also runs from
     * `ViewModel.onCleared`, when the view model scope is already cancelled and a launch there
     * would never run, leaving a clangd process alive for every project that was opened.
     */
    private fun stopInBackground(session: ClangdSession) {
        lastStop = thread(name = "clangd-stop", isDaemon = true) { runCatching { session.stop() } }
    }

    /** The editor text of [path] changed: tell clangd after a short pause (diagnostics follow). */
    fun textChanged(path: String, text: String) = textChanged(path) { text }

    /**
     * Like [textChanged], but reads the text only when the pause is over, on the caller's
     * thread (the editor's): typing in a big file no longer copies the whole file on every key.
     */
    fun textChanged(path: String, text: () -> String) {
        if (!ClangdSession.supports(File(path))) return
        pendingSync.remove(path)?.cancel()
        val job = scope.launch {
            delay(SYNC_DELAY_MS)
            val current = text()
            texts[path] = current
            withContext(dispatchers.io) { withSession { it.sync(File(path), current) } }
        }
        pendingSync[path] = job
        // Finished jobs would otherwise keep the last text of every edited file alive.
        job.invokeOnCompletion { pendingSync.remove(path, job) }
    }

    fun opened(path: String, text: String) = opened(path) { text }

    /** Like [opened], but copies the text only for files clangd reads (not a big log or data file). */
    fun opened(path: String, text: () -> String) {
        if (!ClangdSession.supports(File(path))) return
        val text = text()
        texts[path] = text
        scope.launch(dispatchers.io) { withSession { it.sync(File(path), text) } }
    }

    fun saved(path: String) {
        scope.launch(dispatchers.io) { withSession { it.saved(File(path)) } }
    }

    fun closed(path: String) {
        texts.remove(path)
        pendingSync.remove(path)?.cancel()
        _diagnostics.update { it - path }
        scope.launch(dispatchers.io) { withSession { it.close(File(path)) } }
    }

    override fun completion(path: String, text: String, position: Position): CompletionResult? {
        val file = File(path)
        if (!ClangdSession.supports(file)) return null
        val s = liveSession() ?: return null
        texts[path] = text
        pendingSync.remove(path)?.cancel()
        val request = runCatching { s.completion(file, text, position) }.getOrNull() ?: return null
        return try {
            request.get(COMPLETION_TIMEOUT_MS, TimeUnit.MILLISECONDS)
        } catch (e: InterruptedException) {
            // The editor dropped this request (the user kept typing): stop clangd working on it.
            request.cancel(true)
            Thread.currentThread().interrupt()
            null
        } catch (e: Exception) {
            request.cancel(true)
            null
        }
    }

    suspend fun definition(path: String, text: String, position: Position): List<Location> = call { s ->
        s.definition(File(path), text, position).await()
    }.orEmpty()

    suspend fun references(path: String, text: String, position: Position): List<Location>? = call { s ->
        s.references(File(path), text, position).await()
    }

    /** Parameter hints at [position]; null when the caret is not in a call (or clangd is busy). */
    suspend fun signatureHelp(path: String, text: String, position: Position): SignatureHelp? = call { s ->
        s.signatureHelp(File(path), text, position).await()
    }

    suspend fun rename(path: String, text: String, position: Position, newName: String): WorkspaceEdit? = call { s ->
        s.rename(File(path), text, position, newName).await()
    }

    suspend fun hover(path: String, text: String, position: Position): String? = call { s ->
        s.hover(File(path), text, position).await()
    }

    private suspend fun <T> call(block: suspend (ClangdSession) -> T): T? = withContext(dispatchers.io) {
        val s = liveSession() ?: return@withContext null
        withTimeoutOrNull(REQUEST_TIMEOUT_MS) { runCatching { block(s) }.getOrNull() }
    }

    private fun withSession(block: (ClangdSession) -> Unit) {
        liveSession()?.let { runCatching { block(it) } }
    }

    /**
     * The session, restarting clangd (a few times) when it crashed.
     *
     * Synchronized: completion runs on the editor's thread and the other requests on IO. Two
     * callers that both saw the crashed clangd would both restart it, and the second could clear
     * the session the first restart had just set, leaving that clangd running with no owner.
     */
    @Synchronized
    private fun liveSession(): ClangdSession? {
        val current = session ?: return null
        if (current.isAlive) return current
        session = null
        val request = request
        if (request != null && restarts < MAX_RESTARTS) {
            restarts++
            start(request, options)
        } else {
            _status.value = IntelStatus.Unavailable("clangd stopped")
        }
        return null
    }

    private companion object {
        const val SYNC_DELAY_MS = 350L
        const val COMPLETION_TIMEOUT_MS = 4_000L
        const val REQUEST_TIMEOUT_MS = 10_000L
        const val MAX_RESTARTS = 3
        const val HIDDEN_STOP_DELAY_MS = 30_000L

        /** How long a reanalysis waits for the old clangd to exit (it is killed after 1 s). */
        const val STOP_WAIT_MS = 3_000L
    }
}
