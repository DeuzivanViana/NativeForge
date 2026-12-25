package io.nativeforge.core.remote

import io.nativeforge.core.build.BuildCleaner
import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.common.Logger
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.ThermalLevel
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.text.AnsiColor
import io.nativeforge.core.common.text.AnsiSpan
import io.nativeforge.core.common.text.AnsiStyle
import io.nativeforge.core.common.text.AnsiText
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectAppearance
import io.nativeforge.core.project.model.ProjectColor
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.ProjectIcon
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import io.nativeforge.core.remote.http.HttpHandler
import io.nativeforge.core.remote.http.HttpReply
import io.nativeforge.core.remote.http.HttpRequest
import io.nativeforge.core.remote.http.HttpResponse
import io.nativeforge.core.remote.http.HttpServer
import io.nativeforge.core.remote.http.HttpServerOptions
import io.nativeforge.core.remote.http.Respond
import io.nativeforge.core.remote.http.RespondStream
import io.nativeforge.core.remote.http.Upgrade
import io.nativeforge.core.remote.http.WebSocket
import io.nativeforge.core.remote.http.WebSocketListener
import io.nativeforge.core.remote.screen.ScreenHub
import io.nativeforge.core.remote.screen.ScreenViewer
import io.nativeforge.core.remote.screen.StreamSize
import io.nativeforge.core.remote.security.AccessControl
import io.nativeforge.core.remote.security.NetworkPolicy
import io.nativeforge.core.remote.security.PairingResult
import io.nativeforge.core.remote.security.TrustedBrowser
import io.nativeforge.core.vcs.GitUrls
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.serialization.json.JsonObject
import java.io.File
import java.net.ServerSocket
import java.util.concurrent.CopyOnWriteArraySet
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong

/** Server settings the user can change. */
data class RemoteServerConfig(
    /** Stop after this long without anything done from a browser; 0 never stops. */
    val idleTimeoutMillis: Long = TimeUnit.MINUTES.toMillis(30),
    /** Refuse peers outside local networks (see [NetworkPolicy.isLocalPeer]). */
    val localNetworksOnly: Boolean = true,
    /**
     * Whether a connection that arrived on this local address of the phone is served. The app
     * refuses its mobile data interfaces: carriers hand out 10.x and 100.64.x addresses that
     * look private but are shared with the carrier's other customers.
     */
    val acceptLocalAddress: (java.net.InetAddress) -> Boolean = { true },
)

/** What the app shows about a running server. */
data class RemoteServerStatus(
    val port: Int,
    val connectedBrowsers: Int,
    val buildRunning: Boolean,
    val lastActivityMillis: Long,
)

/**
 * The web IDE's server: static files, a JSON API over HTTPS and three WebSocket channels
 * (`/ws` for events, build output and clangd; `/ws/terminal` for terminal bytes;
 * `/ws/screen` for the video of a streamed program and its input).
 *
 * Security model (see docs/SECURITY.md, "Remote access"):
 * * Only the pairing endpoint and the page's own static files answer without a session.
 *   Everything else needs the `__Host-nf_session` cookie (HttpOnly, Secure, SameSite=Strict)
 *   of a browser paired with a one-time code ([AccessControl]).
 * * Requests must carry an allowed Host (DNS rebinding) and, when they change state or open a
 *   WebSocket, an Origin equal to the server's own (CSRF, cross-site WebSockets).
 * * File access is confined to project folders ([ProjectFiles]).
 * * Strict CSP and the usual hardening headers on every response.
 */
class RemoteServer(
    private val backend: RemoteBackend,
    private val access: AccessControl,
    private val logger: Logger,
    private val config: RemoteServerConfig = RemoteServerConfig(),
    private val assets: StaticAssets = StaticAssets(),
    private val clock: () -> Long = System::currentTimeMillis,
) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mainSockets = CopyOnWriteArraySet<WebSocket>()
    private val terminals = TerminalHub(backend.ptyFactory, logger)
    private val intel = CodeIntelHub(backend, logger, ::broadcast)
    private val screen = ScreenHub(logger, clock).also { it.onEvent = ::broadcast }
    private val search = SearchApi()
    private val git by lazy { backend.git?.let(::GitApi) }
    private val cloning = java.util.concurrent.atomic.AtomicBoolean()
    private val screenSockets = CopyOnWriteArraySet<WebSocket>()
    private val lastActivity = AtomicLong(clock())
    private var http: HttpServer? = null
    private var scheduler: ScheduledExecutorService? = null
    private var previousOnChanged: () -> Unit = {}

    @Volatile private var buildJob: Job? = null

    /**
     * True from the start of a build until its `build.done` was sent. Not `buildJob.isActive`:
     * the job goes on after `build.done` (it refreshes clangd and may start the program), and
     * the status sent with `build.done` would still say a build is running.
     */
    @Volatile private var building = false
    @Volatile private var buildProject: String? = null

    /** Counts builds, so a browser can tell whether it missed one. */
    @Volatile private var buildId = 0
    private val buildLog = ArrayDeque<JsonObject>()
    private val buildDiagnostics = ArrayList<JsonObject>()
    @Volatile private var lastBuild: JsonObject? = null
    private val artifacts = java.util.concurrent.ConcurrentHashMap<String, BuildArtifact>()

    /** Called (on a background thread) when the server stops itself after [RemoteServerConfig.idleTimeoutMillis]. */
    @Volatile var onIdle: () -> Unit = {}

    /** Called whenever [status] may have changed (browsers connect, builds start or finish). */
    @Volatile var onStatusChanged: () -> Unit = {}

    val status: RemoteServerStatus
        get() = RemoteServerStatus(http?.port ?: 0, mainSockets.size, building, lastActivity.get())

    /** Starts serving on [serverSocket] (an SSLServerSocket from [io.nativeforge.core.remote.security.TlsIdentity]). */
    fun start(serverSocket: ServerSocket, options: HttpServerOptions = HttpServerOptions()) {
        check(http == null) { "Already started" }
        val server = HttpServer(
            serverSocket = serverSocket,
            handler = HttpHandler(::route),
            logger = logger,
            options = options,
            acceptPeer = { !config.localNetworksOnly || NetworkPolicy.isLocalPeer(it) },
            acceptLocal = { it.isLoopbackAddress || config.acceptLocalAddress(it) },
            // Only a paired browser may send big bodies (uploads); pairing requests are tiny.
            isTrusted = { headers -> access.authenticate(HttpRequest.cookieFrom(headers["cookie"], COOKIE)) != null },
            decorate = ::securityHeaders,
        )
        http = server
        server.start()
        previousOnChanged = access.onChanged
        access.onChanged = { previousOnChanged(); dropRevokedSockets() }
        scheduler = Executors.newSingleThreadScheduledExecutor { Thread(it, "nf-remote-timer").apply { isDaemon = true } }.also {
            it.scheduleWithFixedDelay(::tick, 30, 30, TimeUnit.SECONDS)
        }
        logger.info(TAG, "Remote access listening on port ${server.port}")
    }

    fun stop() {
        scheduler?.shutdownNow()
        scheduler = null
        buildJob?.cancel()
        mainSockets.forEach { runCatching { it.close(1001, "Server stopped") } }
        mainSockets.clear()
        terminals.closeAll()
        screen.stop("Remote access stopped")
        intel.stop()
        http?.stop()
        http = null
        scope.cancel()
        access.onChanged = previousOnChanged
    }

    /** The phone's temperature changed: streamed programs lower their frame rate when it is hot. */
    fun thermalChanged(level: ThermalLevel) = screen.thermalChanged(level)

    /** Pushes the app's current theme to every browser (call when the user changes it). */
    fun themeChanged() = broadcast(Json.obj("t" to "theme", "theme" to themeJson()))

    private fun touch() = lastActivity.set(clock())

    private fun tick() {
        // A session that ended by age stops receiving too, not only sending.
        dropRevokedSockets(notify = false)
        mainSockets.forEach { socket -> runCatching { socket.ping() }.onFailure { mainSockets.remove(socket) } }
        terminals.list().forEach { session -> session.clients.forEach { runCatching { it.ping() } } }
        screenSockets.forEach { runCatching { it.ping() } }
        if (building) touch()
        // Watching a program counts as activity, even without input.
        if ((screen.session?.viewerCount ?: 0) > 0) touch()
        val idle = config.idleTimeoutMillis
        if (idle > 0 && clock() - lastActivity.get() > idle) {
            logger.info(TAG, "Stopping remote access after ${idle / 60000} idle minutes")
            onIdle()
        }
    }

    // ---------------------------------------------------------------- routing

    private fun route(request: HttpRequest): HttpReply {
        if (!NetworkPolicy.isAllowedHost(request.header("host"))) {
            return Respond(HttpResponse.error(421, "Open this page by the address shown in the app"))
        }
        val changesState = request.method != "GET" && request.method != "HEAD"
        if ((changesState || request.isWebSocketUpgrade) && !NetworkPolicy.isSameOrigin(request.header("origin"), request.header("host"))) {
            return Respond(HttpResponse.error(403, "Cross-origin request refused"))
        }

        // Public: the page and its static files (code only, no data), and pairing.
        when {
            request.method == "GET" && (request.path == "/" || request.path == "/index.html") -> return Respond(assets.index(request))
            request.path.startsWith("/a/") -> return Respond(assets.serve(request) ?: HttpResponse.error(404, "Not found"))
            request.path == "/api/hello" -> return Respond(hello(request))
            request.path == "/api/pair" && request.method == "POST" -> return Respond(pair(request))
            request.path == "/favicon.ico" -> return Respond(HttpResponse.empty(404))
        }

        if (!NetworkPolicy.isOwnFetch(request.header("sec-fetch-site"))) return Respond(HttpResponse.error(403, "Cross-origin request refused"))
        val token = request.cookie(COOKIE)
        val browser = access.authenticate(token) ?: return Respond(HttpResponse.error(401, "Pair this browser with the code shown in the app"))
        touch()
        return try {
            authenticated(request, token!!, browser)
        } catch (e: FileAccessException) {
            Respond(HttpResponse.error(e.status, e.message ?: "File error"))
        } catch (e: IllegalArgumentException) {
            Respond(HttpResponse.error(400, e.message ?: "Bad request"))
        } catch (e: IllegalStateException) {
            Respond(HttpResponse.error(409, e.message ?: "Conflict"))
        }
    }

    private fun authenticated(request: HttpRequest, token: String, browser: TrustedBrowser): HttpReply {
        // GET and HEAD skip the Origin check in [route], so only routes that change nothing may answer them.
        if (request.method !in allowedMethods(request.path)) return Respond(HttpResponse.error(405, "Method not allowed"))
        val get = request.method == "GET" || request.method == "HEAD"
        return when (request.path) {
            "/ws" -> if (request.isWebSocketUpgrade) Upgrade(MainChannel(token)) else Respond(HttpResponse.error(400, "WebSocket expected"))
            "/ws/terminal" -> {
                val session = terminals[request.query["id"]] ?: return Respond(HttpResponse.error(404, "No such terminal"))
                if (request.isWebSocketUpgrade) Upgrade(TerminalChannel(session, token)) else Respond(HttpResponse.error(400, "WebSocket expected"))
            }
            "/ws/screen" ->
                if (request.isWebSocketUpgrade) Upgrade(ScreenChannel(token, request.query["id"])) else Respond(HttpResponse.error(400, "WebSocket expected"))
            "/api/logout" -> { access.logout(token); Respond(HttpResponse.json("{}").header("Set-Cookie", clearCookie())) }
            "/api/bootstrap" -> Respond(HttpResponse.json(bootstrap(browser).toString()))
            "/api/build" -> Respond(HttpResponse.json(buildStateJson().toString()))
            "/api/theme" -> Respond(HttpResponse.json(themeJson().toString()))
            "/api/projects" -> if (get) Respond(HttpResponse.json(projectsJson().toString())) else Respond(createProject(request))
            "/api/projects/remove" -> Respond(removeProject(request))
            "/api/projects/duplicate" -> Respond(created(runBlocking { backend.duplicateProject(project(bodyJson(request).string("project"))) }))
            "/api/projects/clone" -> Respond(cloneProject(request))
            "/api/projects/config" -> Respond(changeConfig(request))
            "/api/projects/clean" -> Respond(cleanProject(request))
            "/api/archive" -> archive(project(request.query["project"]))
            "/api/programs" -> Respond(HttpResponse.json(programsJson(project(request.query["project"])).toString()))
            "/api/search" -> bodyJson(request).let { Respond(HttpResponse.json(search.search(project(it.string("project")), it).toString())) }
            "/api/replace" -> Respond(replaceInProject(request))
            "/api/git" -> if (get) Respond(HttpResponse.json(gitApi().status(project(request.query["project"])).toString())) else Respond(gitOperation(request))
            "/api/git/diff" -> Respond(HttpResponse.json(gitApi().diff(project(request.query["project"]), request.query["path"].orEmpty(), request.query["commit"]).toString()))
            "/api/git/log" -> Respond(HttpResponse.json(gitApi().log(project(request.query["project"]), request.query["skip"]?.toIntOrNull() ?: 0).toString()))
            "/api/git/commit" -> Respond(HttpResponse.json(gitApi().commit(project(request.query["project"]), request.query["id"].orEmpty()).toString()))
            "/api/git/branches" -> Respond(HttpResponse.json(gitApi().branches(project(request.query["project"])).toString()))
            "/api/tree" -> Respond(HttpResponse.json(treeJson(project(request.query["project"])).toString()))
            "/api/file" -> when (request.method) {
                "GET", "HEAD" -> Respond(readFile(request))
                "PUT" -> Respond(writeFile(request))
                else -> Respond(HttpResponse.error(405, "Method not allowed"))
            }
            "/api/fs" -> Respond(fileOperation(request))
            "/api/download" -> download(request)
            "/api/artifact" -> artifactDownload(request)
            "/api/terminals" -> if (get) Respond(HttpResponse.json(terminalsJson().toString())) else Respond(openTerminal(request))
            "/api/terminals/close" -> {
                terminals.close(bodyJson(request).string("id").orEmpty())
                Respond(HttpResponse.json("{}"))
            }
            else -> Respond(HttpResponse.error(404, "Not found"))
        }
    }

    /** Methods each authenticated route answers; everything that changes state needs POST (or PUT). */
    private fun allowedMethods(path: String): Set<String> = when (path) {
        "/api/logout", "/api/projects/remove", "/api/projects/duplicate", "/api/projects/clone", "/api/projects/config",
        "/api/projects/clean", "/api/search", "/api/replace", "/api/fs", "/api/terminals/close" -> WRITE
        "/api/projects", "/api/terminals", "/api/git" -> READ + WRITE
        "/api/file" -> READ + "PUT"
        else -> READ
    }

    private fun securityHeaders(request: HttpRequest?, headers: MutableMap<String, String>) {
        // 'self' covers same-host WebSockets in CSP 3; older Safari needs the wss:// origin spelled out.
        val socketOrigin = request?.header("host")?.takeIf(NetworkPolicy::isAllowedHost)?.let { " wss://$it" }.orEmpty()
        headers["Content-Security-Policy"] =
            "default-src 'self'; script-src 'self' ${assets.importMapHash}; style-src 'self' 'unsafe-inline'; " +
            "img-src 'self' data: blob:; media-src 'self' blob:; font-src 'self'; connect-src 'self'$socketOrigin; worker-src 'self' blob:; " +
            "object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"
        headers["X-Content-Type-Options"] = "nosniff"
        headers["X-Frame-Options"] = "DENY"
        headers["Referrer-Policy"] = "no-referrer"
        headers["Cross-Origin-Opener-Policy"] = "same-origin"
        headers["Cross-Origin-Resource-Policy"] = "same-origin"
        headers["Permissions-Policy"] = "camera=(), microphone=(), geolocation=(), payment=(), usb=()"
        if (!headers.containsKey("Cache-Control")) headers["Cache-Control"] = "no-store"
    }

    // ---------------------------------------------------------------- pairing

    private fun hello(request: HttpRequest): HttpResponse {
        val authenticated = access.authenticate(request.cookie(COOKIE)) != null
        return HttpResponse.json(
            Json.obj(
                "authenticated" to authenticated,
                "device" to backend.deviceName,
                "pairing" to (access.currentPairingCode() != null),
            ).toString(),
        )
    }

    private fun pair(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val label = browserLabel(request.header("user-agent"))
        return when (val result = access.pair(body.string("code").orEmpty(), label, NetworkPolicy.peerKey(request.remoteAddress))) {
            is PairingResult.Paired -> {
                logger.info(TAG, "Browser paired: ${result.browser.label} from ${request.remoteAddress.hostAddress}")
                onStatusChanged()
                HttpResponse.json(Json.obj("ok" to true).toString()).header(
                    "Set-Cookie",
                    "$COOKIE=${result.token}; Path=/; Max-Age=${TimeUnit.DAYS.toSeconds(30)}; HttpOnly; Secure; SameSite=Strict",
                )
            }
            PairingResult.WrongCode -> {
                // Slows down guessing on top of the attempt limit.
                Thread.sleep(400)
                HttpResponse.error(401, "Wrong code")
            }
            PairingResult.TooManyAttempts -> HttpResponse.error(429, "Too many wrong codes from this computer: create a new code in the app")
            PairingResult.NoActiveCode -> HttpResponse.error(410, "No active code: create one in the app (Remote access)")
        }
    }

    private fun clearCookie() = "$COOKIE=; Path=/; Max-Age=0; HttpOnly; Secure; SameSite=Strict"

    /** Closes the connections of browsers that were revoked or logged out. */
    private fun dropRevokedSockets(notify: Boolean = true) {
        val sockets = ArrayList(mainSockets) + terminals.list().flatMap { it.clients } + screenSockets
        sockets.forEach { socket ->
            val token = socket.attachment as? String ?: return@forEach
            if (access.authenticate(token) == null) runCatching { socket.close(4001, "Signed out") }
        }
        if (notify) onStatusChanged()
    }

    // ---------------------------------------------------------------- projects

    private fun project(key: String?): Project {
        require(!key.isNullOrBlank()) { "Missing project" }
        val result = runBlocking { withTimeout(15_000) { backend.openProject(key) } }
        return when (result) {
            is Outcome.Success -> result.value
            is Outcome.Failure -> throw FileAccessException(404, result.error.message)
        }
    }

    private fun files(project: Project) = ProjectFiles(project.root, setOf(project.buildDirectory))

    /**
     * The files of [project] for a request that changes them. A read-only project
     * ([io.nativeforge.core.project.model.ProjectConfig.readOnly]) refuses, as the app's editor does;
     * the flag is read from nativeforge.json at each request, so turning it off in the app applies at once.
     */
    private fun writableFiles(project: Project): ProjectFiles {
        if (project.config.readOnly) throw FileAccessException(403, "This project is read-only. Turn read-only mode off in the app to change it.")
        return files(project)
    }

    private fun bootstrap(browser: TrustedBrowser) = Json.obj(
        "app" to backend.appVersion,
        "device" to backend.deviceName,
        "browser" to browser.label,
        "theme" to themeJson(),
        "projects" to projectsJson(),
        "templates" to templatesJson(),
        "icons" to ProjectIcon.entries.map { it.id },
        "colors" to ProjectColor.entries.map { mapOf("id" to it.id, "color" to "#%06X".format(it.argb and 0xFFFFFF)) },
        "git" to (git != null),
        "intel" to intel.status,
        "terminals" to terminalsJson(),
        "screen" to screen.session?.let { Json.obj("id" to it.id, "title" to it.title, "project" to it.project) },
    )

    private fun projectsJson() = runBlocking { backend.listProjects() }.map(::projectJson)

    private fun projectJson(project: Project) = Json.obj(
        "key" to project.key,
        "name" to project.name,
        "path" to project.root.path,
        "external" to project.isExternal,
        "language" to project.config.language.name,
        "standard" to project.config.standard,
        "buildSystem" to project.config.buildSystem.displayName,
        "runtime" to project.config.runtime.name,
        "packages" to project.config.packages,
        "readOnly" to project.config.readOnly,
        // Null: the browser uses the tab width from its settings.
        "tabWidth" to project.config.ownTabWidth,
        "modified" to project.root.lastModified(),
        "icon" to project.config.appearance.iconFor(project.config.runtime).id,
        "color" to project.config.appearance.chosenColor?.let { "#%06X".format(it.argb and 0xFFFFFF) },
        "initials" to ProjectAppearance.initials(project.name),
        "branch" to GitApi.branchOf(project.root),
        "runTarget" to project.config.runTarget,
        "hasTargets" to ProgramTargets.supports(project.config.buildSystem),
    )

    private fun templatesJson() = backend.templates().map { t ->
        Json.obj(
            "id" to t.id,
            "name" to t.displayName,
            "description" to t.description,
            "details" to t.details,
            "category" to t.category.displayName,
            "runtime" to t.runtime.name,
            "languages" to t.languages.map { it.name },
            "buildSystems" to t.buildSystems.map { mapOf("id" to it.name, "name" to it.displayName) },
            "packages" to t.requiredPackages,
            "standards" to t.languages.associate { it.name to ProjectOptions.standardsFor(it) },
        )
    }

    private fun createProject(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val name = body.string("name")?.trim().orEmpty()
        val template: ProjectTemplate = backend.templates().firstOrNull { it.id == body.string("template") }
            ?: throw IllegalArgumentException("Unknown template")
        val defaults = template.defaultOptions()
        val language = body.string("language")?.let { v -> Language.entries.firstOrNull { it.name == v } }?.takeIf { it in template.languages } ?: defaults.language
        val buildSystem = body.string("buildSystem")?.let { v -> BuildSystemKind.entries.firstOrNull { it.name == v } }?.takeIf { it in template.buildSystems }
            ?: defaults.buildSystem
        val standard = body.string("standard")?.takeIf { it in ProjectOptions.standardsFor(language) } ?: language.defaultStandard
        val options = defaults.copy(language = language, buildSystem = buildSystem, standard = standard)
        return created(runBlocking { backend.createProject(name, template, options) })
    }

    private fun created(result: Outcome<Project>): HttpResponse = when (result) {
        is Outcome.Success -> HttpResponse.json(projectJson(result.value).toString(), 201)
        is Outcome.Failure -> HttpResponse.error(400, result.error.message)
    }

    private fun cloneProject(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val url = body.string("url")?.trim().orEmpty()
        // The app checks the address too; here a bad one is refused before anything starts.
        GitUrls.validate(url)?.let { return HttpResponse.error(400, it) }
        check(cloning.compareAndSet(false, true)) { "Another clone is running" }
        try {
            return created(runBlocking { backend.cloneProject(url, body.string("name")?.trim().orEmpty().ifEmpty { GitUrls.projectName(url) }) })
        } finally {
            cloning.set(false)
        }
    }

    /** Changes the few settings the browser offers: read-only mode, the program to run, icon and colour. */
    private fun changeConfig(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val project = project(body.string("project"))
        val now = project.config
        val icon = body.string("icon")
        val color = body.string("color")
        require(icon == null || icon == ProjectAppearance.AUTO || ProjectIcon.fromId(icon) != null) { "Unknown icon" }
        require(color == null || color == ProjectAppearance.AUTO || ProjectColor.fromId(color) != null) { "Unknown color" }
        val changed = now.copy(
            readOnly = body.bool("readOnly") ?: now.readOnly,
            runTarget = body.string("runTarget") ?: now.runTarget,
            appearance = now.appearance.copy(icon = icon ?: now.appearance.icon, color = color ?: now.appearance.color),
        )
        return when (val saved = runBlocking { backend.saveConfig(project, changed) }) {
            is Outcome.Success -> {
                broadcast(Json.obj("t" to "fs", "project" to project.key, "path" to ProjectConfig.FILE_NAME))
                HttpResponse.json(projectJson(saved.value).toString())
            }
            is Outcome.Failure -> HttpResponse.error(400, saved.error.message)
        }
    }

    private fun cleanProject(request: HttpRequest): HttpResponse {
        val project = project(bodyJson(request).string("project"))
        // Under the lock that starts builds: none may begin while the folder is emptied.
        val result = synchronized(buildStartLock) {
            check(!building) { "Wait for the build to finish" }
            artifacts.remove(project.key)
            BuildCleaner.clean(project)
        }
        if (result.failed.isNotEmpty()) return HttpResponse.error(500, "Could not delete ${result.failed.joinToString { File(it).name }}")
        return HttpResponse.json("{}")
    }

    /** The project's source as a zip, made in a temporary file that goes away once sent. */
    private fun archive(project: Project): HttpReply {
        val file = File.createTempFile("nf-source", ".zip")
        try {
            SourceArchive.write(project, file.outputStream())
            // The file is opened here: once deleted it lives on until the download closes it.
            val input = file.inputStream()
            return RespondStream(200, "application/zip", file.length(), attachment(SourceArchive.fileName(project))) { input }
        } finally {
            file.delete()
        }
    }

    private fun programsJson(project: Project) = Json.obj(
        "current" to project.config.runTarget,
        "programs" to ProgramTargets.programs(project)?.map { mapOf("name" to it.name, "test" to it.isTest) },
    )

    private fun replaceInProject(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val project = project(body.string("project"))
        val files = writableFiles(project)
        return HttpResponse.json(search.replace(project, files, body) { path -> intel.saved(files.resolve(path)) }.toString()).also { filesChanged(project) }
    }

    // ---------------------------------------------------------------- git

    private fun gitApi(): GitApi = git ?: throw FileAccessException(404, "Git is not available")

    private fun gitOperation(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val project = project(body.string("project"))
        try {
            return HttpResponse.json(Json.obj("message" to gitApi().run(project, body)).toString())
        } finally {
            // Also after a failure: a pull that stops at conflicts has changed files.
            filesChanged(project)
        }
    }

    /** Tells every browser to read the project's files again. */
    private fun filesChanged(project: Project) = broadcast(Json.obj("t" to "fs", "project" to project.key, "path" to ""))

    private fun removeProject(request: HttpRequest): HttpResponse {
        val project = project(bodyJson(request).string("project"))
        return when (val result = runBlocking { backend.removeProject(project) }) {
            is Outcome.Success -> HttpResponse.json("{}")
            is Outcome.Failure -> HttpResponse.error(400, result.error.message)
        }
    }

    // ---------------------------------------------------------------- files

    private fun treeJson(project: Project) = Json.obj(
        "project" to projectJson(project),
        "entries" to files(project).tree().map { mapOf("path" to it.path, "dir" to it.isDirectory, "size" to it.size) },
    )

    private fun readFile(request: HttpRequest): HttpResponse {
        val result = files(project(request.query["project"])).readText(request.query["path"].orEmpty())
        return HttpResponse.json(
            Json.obj("text" to result.text, "binary" to (result.text == null), "size" to result.size, "modified" to result.modified).toString(),
        )
    }

    private fun writeFile(request: HttpRequest): HttpResponse {
        val project = project(request.query["project"])
        val files = writableFiles(project)
        val path = request.query["path"].orEmpty()
        val expected = request.query["expected"]?.toLongOrNull()
        // The editor saves text; an upload keeps its bytes.
        val modified = if (request.query["text"] == "1") files.writeText(path, String(request.body, Charsets.UTF_8), expected) else files.write(path, request.body, expected)
        val file = files.resolve(path)
        intel.saved(file)
        broadcast(Json.obj("t" to "fs", "project" to project.key, "path" to path))
        return HttpResponse.json(Json.obj("modified" to modified).toString())
    }

    private fun fileOperation(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val project = project(body.string("project"))
        val files = writableFiles(project)
        val path = body.string("path").orEmpty()
        when (body.string("op")) {
            "mkdir" -> files.createDirectory(path)
            "touch" -> files.createFile(path)
            "rename" -> files.rename(path, body.string("to").orEmpty())
            "copy" -> files.copy(path, body.string("to").orEmpty())
            "delete" -> { intel.close(files.resolve(path)); files.delete(path) }
            else -> throw IllegalArgumentException("Unknown operation")
        }
        broadcast(Json.obj("t" to "fs", "project" to project.key, "path" to path))
        return HttpResponse.json("{}")
    }

    private fun download(request: HttpRequest): HttpReply {
        val project = project(request.query["project"])
        val file = files(project).resolve(request.query["path"])
        if (!file.isFile) return Respond(HttpResponse.error(404, "No such file"))
        return stream(file)
    }

    private fun artifactDownload(request: HttpRequest): HttpReply {
        val artifact = artifacts[request.query["project"].orEmpty()] ?: return Respond(HttpResponse.error(404, "Build the project first"))
        if (!artifact.file.isFile) return Respond(HttpResponse.error(404, "Build the project first"))
        return stream(artifact.file)
    }

    private fun stream(file: File): HttpReply {
        return RespondStream(
            status = 200,
            contentType = "application/octet-stream",
            length = file.length(),
            headers = attachment(file.name),
            open = { file.inputStream() },
        )
    }

    private fun attachment(fileName: String): Map<String, String> {
        val name = fileName.filter { it.isLetterOrDigit() || it in "._-+" }.ifEmpty { "download" }
        return mapOf("Content-Disposition" to "attachment; filename=\"$name\"")
    }

    // ---------------------------------------------------------------- terminals

    private fun terminalsJson() = Json.element(
        terminals.list().map { mapOf("id" to it.id, "title" to it.title, "exit" to it.exitCode, "project" to it.project) },
    )

    private fun openTerminal(request: HttpRequest): HttpResponse {
        val body = bodyJson(request)
        val shell = backend.shellCommand()
        val project = body.string("project")?.takeIf { it.isNotBlank() }?.let(::project)
        // "dir": a folder of the project to start in ("Open in terminal" in the explorer).
        val dir = body.string("dir")?.takeIf { it.isNotBlank() && project != null }
        val start = when {
            project == null -> null
            dir != null -> files(project).resolve(dir).takeIf { it.isDirectory } ?: throw FileAccessException(404, "No such folder")
            else -> project.root
        }
        val command = if (start != null) shell.copy(workingDirectory = start.path) else shell
        val title = when {
            project == null -> "Terminal"
            dir != null -> "${project.name}/${dir.trimEnd('/').substringAfterLast('/')}"
            else -> project.name
        }
        val session = terminals.open(command, title, body.int("rows") ?: 24, body.int("cols") ?: 80, project?.key)
        return HttpResponse.json(Json.obj("id" to session.id, "title" to session.title).toString(), 201)
    }

    private inner class TerminalChannel(private val session: TerminalHub.Session, private val token: String) : WebSocketListener {
        override fun onOpen(socket: WebSocket) {
            socket.attachment = token
            session.attach(socket)
        }

        override fun onBinary(socket: WebSocket, data: ByteArray) {
            if (!signedIn(socket)) return
            touch()
            session.write(data)
        }

        override fun onText(socket: WebSocket, text: String) {
            if (!signedIn(socket)) return
            val message = Json.parseObject(text) ?: return
            when (message.string("t")) {
                "resize" -> session.resize(message.int("rows") ?: 24, message.int("cols") ?: 80)
                "input" -> { touch(); session.write(message.string("data").orEmpty().toByteArray()) }
            }
        }

        override fun onClose(socket: WebSocket) = session.detach(socket)

        /** Like the other channels: a browser signed out (or expired) types nothing more into a shell. */
        private fun signedIn(socket: WebSocket): Boolean {
            if (access.authenticate(token) != null) return true
            socket.close(4001, "Signed out")
            return false
        }
    }

    // ---------------------------------------------------------------- program screen

    /** Video of a streamed program to one browser, and that browser's keyboard and mouse back. */
    private inner class ScreenChannel(private val token: String, private val id: String?) : WebSocketListener {
        @Volatile private var viewer: ScreenHub.Viewer? = null

        override fun onOpen(socket: WebSocket) {
            socket.attachment = token
            screenSockets += socket
            viewer = screen.attach(
                object : ScreenViewer {
                    override fun sendText(text: String) = socket.sendText(text)
                    override fun sendBinary(data: ByteArray) = socket.sendBinary(data)
                    override fun close() = socket.close(1000, "Ended")
                },
                id,
            )
            if (viewer == null) socket.close(4004, "The program is not running")
        }

        override fun onText(socket: WebSocket, text: String) {
            if (access.authenticate(token) == null) {
                socket.close(4001, "Signed out")
                return
            }
            touch()
            viewer?.receive(text)
        }

        /** Pointer and wheel input, in the compact binary form (see [ScreenHub.Viewer.receive]). */
        override fun onBinary(socket: WebSocket, data: ByteArray) {
            if (access.authenticate(token) == null) {
                socket.close(4001, "Signed out")
                return
            }
            touch()
            viewer?.receive(data)
        }

        override fun onClose(socket: WebSocket) {
            screenSockets -= socket
            viewer?.close()
        }
    }

    // ---------------------------------------------------------------- main channel

    private inner class MainChannel(private val token: String) : WebSocketListener {
        override fun onOpen(socket: WebSocket) {
            socket.attachment = token
            mainSockets += socket
            onStatusChanged()
        }

        override fun onClose(socket: WebSocket) {
            mainSockets -= socket
            onStatusChanged()
        }

        override fun onText(socket: WebSocket, text: String) {
            if (access.authenticate(token) == null) {
                socket.close(4001, "Signed out")
                return
            }
            val message = Json.parseObject(text) ?: return
            val type = message.string("t") ?: return
            if (type == "ping") return
            touch()
            try {
                handle(socket, type, message)
            } catch (e: Exception) {
                message.int("id")?.let { id -> reply(socket, id, null, e.message ?: "Error") }
            }
        }
    }

    private fun handle(socket: WebSocket, type: String, message: JsonObject) {
        val id = message.int("id")
        when (type) {
            "build" -> {
                val project = project(message.string("project"))
                // A cloned, copied or opened project: the browser asks the user first, then sends trust=true.
                if (!backend.isTrusted(project)) {
                    if (message.bool("trust") != true) {
                        runCatching {
                            socket.sendText(
                                Json.obj(
                                    "t" to "build.untrusted",
                                    "project" to project.key,
                                    "name" to project.name,
                                    "risks" to ProjectTrust.risks(project),
                                    "message" to ProjectTrust.UNTRUSTED_MESSAGE,
                                ).toString(),
                            )
                        }
                        return
                    }
                    backend.trust(project)
                }
                startBuild(project, run = if (message.bool("run") == true) runTarget(message) else null)
            }
            "cancel" -> buildJob?.cancel()
            "run" -> runLast(project(message.string("project")), runTarget(message))
            "screen.stop" -> screen.stop()
            "project.close" -> {
                closeProject(message.string("project").orEmpty())
                if (id != null) reply(socket, id, null, null)
            }
            "lsp.sync" -> {
                val project = project(message.string("project"))
                intel.sync(project, files(project).resolve(message.string("path")), message.string("text").orEmpty())
            }
            "lsp.close" -> {
                val project = project(message.string("project"))
                intel.close(files(project).resolve(message.string("path")))
            }
            "lsp.complete", "lsp.hover", "lsp.definition", "lsp.references", "lsp.rename", "lsp.format" -> scope.launch {
                val result = runCatching {
                    val project = project(message.string("project"))
                    val file = files(project).resolve(message.string("path"))
                    val text = message.string("text").orEmpty()
                    val line = message.int("line") ?: 0
                    val ch = message.int("ch") ?: 0
                    when (type) {
                        "lsp.complete" -> intel.completion(project, file, text, line, ch)
                        "lsp.hover" -> intel.hover(project, file, text, line, ch)?.let { Json.element(it) }
                        "lsp.definition" -> Json.element(intel.definition(project, file, text, line, ch))
                        "lsp.references" -> Json.element(intel.references(project, file, text, line, ch))
                        "lsp.rename" -> Json.element(intel.rename(project, file, text, line, ch, message.string("name").orEmpty()))
                        else -> intel.format(project, file, text, message.int("tabSize") ?: 4)?.let { Json.element(it) }
                    }
                }
                if (id != null) reply(socket, id, result.getOrNull(), result.exceptionOrNull()?.message)
            }
            else -> if (id != null) reply(socket, id, null, "Unknown request")
        }
    }

    private fun reply(socket: WebSocket, id: Int, result: Any?, error: String?) {
        runCatching { socket.sendText(Json.obj("t" to "reply", "id" to id, "result" to result, "error" to error).toString()) }
    }

    private fun broadcast(message: JsonObject) {
        val text = message.toString()
        mainSockets.forEach { socket -> runCatching { socket.sendText(text) }.onFailure { mainSockets.remove(socket) } }
    }

    // ---------------------------------------------------------------- build and run

    /** The current or last build, for a page that was just opened or lost its connection meanwhile. */
    private fun buildStateJson() = synchronized(buildLog) {
        Json.obj(
            "id" to buildId,
            "running" to building,
            "project" to buildProject,
            "log" to buildLog.toList(),
            "diagnostics" to buildDiagnostics.toList(),
            "last" to lastBuild,
        )
    }

    /** Where a graphical program shows: the browser (streamed, the default) or the phone's screen. */
    private class RunTarget(val onPhone: Boolean, val width: Int, val height: Int)

    private fun runTarget(message: JsonObject) =
        RunTarget(message.string("on") == "phone", message.int("w") ?: 1280, message.int("h") ?: 720)

    /** A program to start when its project's build succeeds; compared by identity. */
    private class PendingRun(val project: String, val target: RunTarget)

    private val pendingRuns = java.util.concurrent.ConcurrentHashMap.newKeySet<PendingRun>()

    /** Held while a program starts, so [closeProject] either prevents the start or ends the program. */
    private val runLock = Any()

    /**
     * The browser left [project]: ends the programs it runs, in the console and on the streamed
     * screen, and does not start the one a build in progress would. Shells keep running, and so
     * does a program sent to the phone's own screen, which is used there.
     */
    private fun closeProject(project: String): Unit = synchronized(runLock) {
        pendingRuns.removeIf { it.project == project }
        terminals.closePrograms(project)
        if (screen.session?.project == project) screen.stop("Project closed")
    }

    /** Two browsers (or two tabs) can ask for a build at the same moment, each on its own socket thread. */
    private val buildStartLock = Any()

    private fun startBuild(project: Project, run: RunTarget?): Unit = synchronized(buildStartLock) {
        if (building) throw IllegalStateException("A build is already running")
        synchronized(buildLog) {
            buildLog.clear()
            buildDiagnostics.clear()
        }
        buildProject = project.key
        val id = buildId + 1
        buildId = id
        val pending = run?.let { PendingRun(project.key, it) }?.also(pendingRuns::add)
        // Created stopped and registered as [buildJob] before the build counts as running, so an
        // earlier job that ends meanwhile sees it is no longer current and leaves the flag alone.
        val job = scope.launch(start = CoroutineStart.LAZY) {
            var finished: BuildEvent.Finished? = null
            // Colors carry over to the next line of the same stream.
            val styles = HashMap<OutputStream, AnsiStyle>()
            try {
                backend.build(project).collect { event ->
                    when (event) {
                        is BuildEvent.StepLaunched -> Unit
                        is BuildEvent.StepStarted -> log(project, "[${event.index + 1}/${event.total}] ${event.step.description}", false)
                        is BuildEvent.Output -> {
                            val parsed = AnsiText.parse(event.styled, styles[event.stream] ?: AnsiStyle.DEFAULT)
                            styles[event.stream] = parsed.endStyle
                            log(project, parsed.text, event.stream == OutputStream.STDERR, parsed.spans)
                        }
                        is BuildEvent.DiagnosticReported -> diagnostic(project, event.diagnostic)
                        is BuildEvent.StepFinished -> if (event.exitCode != 0) log(project, "Step failed with exit code ${event.exitCode}", true)
                        is BuildEvent.Finished -> finished = event
                    }
                }
            } catch (e: kotlinx.coroutines.CancellationException) {
                log(project, "Build cancelled", true)
            } catch (e: Exception) {
                log(project, "Build failed: ${e.message}", true)
            }
            val result = finished?.result
            val success = result?.success == true
            result?.artifact?.let { artifacts[project.key] = it }
            if (result != null) {
                log(project, if (success) "Build succeeded in %.1fs".format(result.durationMillis / 1000.0) else "Build failed", !success)
            }
            val summary = Json.obj(
                "project" to project.key,
                "ok" to success,
                "millis" to (result?.durationMillis ?: 0),
                "artifact" to result?.artifact?.file?.name,
            )
            lastBuild = summary
            building = false
            broadcast(Json.obj("t" to "build.done").merge(summary))
            intel.refreshDatabase(project)
            onStatusChanged()
            if (success && pending != null) {
                synchronized(runLock) {
                    if (pendingRuns.remove(pending)) {
                        runCatching { runLast(project, pending.target) }.onFailure { log(project, "Could not run: ${it.message}", true) }
                    }
                }
            }
        }
        buildJob = job
        building = true
        // A job cancelled before it ran (the server stopping) never reaches build.done. Only the
        // current build may clear the flag: a job that already sent build.done goes on (clangd,
        // running the program), and a newer build may have started meanwhile. Set after
        // [buildJob], since a job that is already complete runs this at once.
        job.invokeOnCompletion {
            pending?.let(pendingRuns::remove)
            if (buildJob === job) building = false
        }
        broadcast(Json.obj("t" to "build.start", "id" to id, "project" to project.key, "run" to (run != null)))
        onStatusChanged()
        job.start()
    }

    private fun JsonObject.merge(other: JsonObject) = JsonObject(toMap() + other.toMap())

    private fun log(project: Project, line: String, error: Boolean, spans: List<AnsiSpan> = emptyList()) {
        val fields = arrayOf<Pair<String, Any?>>("line" to line, "err" to error) +
            if (spans.isEmpty()) emptyArray() else arrayOf<Pair<String, Any?>>("spans" to spans.map(::spanJson))
        val entry = Json.obj(*fields)
        synchronized(buildLog) {
            buildLog.addLast(entry)
            while (buildLog.size > MAX_LOG_LINES) buildLog.removeFirst()
        }
        broadcast(Json.obj("t" to "build.log", "project" to project.key, *fields))
    }

    /** `{s, e, fg, bg, b, d, i, u, x}`: colors are a palette index (0-255) or "#RRGGBB". */
    private fun spanJson(span: AnsiSpan): Map<String, Any?> {
        fun color(color: AnsiColor?): Any? = when (color) {
            null -> null
            is AnsiColor.Indexed -> color.index
            is AnsiColor.Rgb -> "#%06X".format(color.rgb and 0xFFFFFF)
        }
        val style = span.style
        return mapOf(
            "s" to span.start, "e" to span.end, "fg" to color(style.foreground), "bg" to color(style.background),
            "b" to style.bold, "d" to style.faint, "i" to style.italic, "u" to style.underline, "x" to style.inverse,
        ).filterValues { it != null && it != false }
    }

    private fun diagnostic(project: Project, diagnostic: Diagnostic) {
        val path = diagnostic.file?.let { raw ->
            val file = File(raw).let { if (it.isAbsolute) it else File(project.root, raw) }
            runCatching { files(project).relativePath(file) }.getOrNull()?.takeUnless { it.startsWith("..") } ?: raw
        }
        val entry = Json.obj(
            "severity" to diagnostic.severity.name.lowercase(),
            "message" to diagnostic.message,
            "path" to path,
            "line" to diagnostic.line,
            "column" to diagnostic.column,
        )
        synchronized(buildLog) { if (buildDiagnostics.size < MAX_DIAGNOSTICS) buildDiagnostics += entry }
        broadcast(Json.obj("t" to "build.diag", "project" to project.key, "d" to entry))
    }

    private fun runLast(project: Project, target: RunTarget): Unit = synchronized(runLock) {
        val artifact = artifacts[project.key]?.takeIf { it.file.isFile } ?: throw IllegalStateException("Build the project first")
        if (project.config.runtime == io.nativeforge.core.project.model.RuntimeKind.CONSOLE) {
            val session = terminals.open(backend.consoleCommand(project, artifact), "▶ ${project.name}", 24, 80, project.key, program = true)
            broadcast(Json.obj("t" to "run.console", "id" to session.id, "title" to session.title, "project" to session.project))
        } else if (!target.onPhone) {
            val (width, height) = StreamSize.fit(target.width, target.height, project.config.export.orientation)
            try {
                screen.start("▶ ${project.name}", project.config.export.orientation, project.key) { sink -> backend.streamProgram(project, artifact, width, height, sink) }
            } catch (e: Exception) {
                logger.warn(TAG, "Could not stream ${project.name}", e)
                broadcast(Json.obj("t" to "run.device", "project" to project.key, "ok" to false, "message" to "Could not show the program here: ${e.message}"))
            }
        } else {
            val error = backend.runOnDevice(project, artifact)
            broadcast(
                Json.obj(
                    "t" to "run.device",
                    "project" to project.key,
                    "ok" to (error == null),
                    "message" to (error ?: "${project.name} is running on the phone's screen"),
                ),
            )
        }
    }

    // ---------------------------------------------------------------- helpers

    private fun themeJson(): JsonObject {
        val theme = backend.theme()
        return Json.obj(
            "dark" to theme.isDark,
            "colors" to theme.colors,
            "editor" to theme.editorThemeJson?.let { runCatching { Json.parser.parseToJsonElement(it) }.getOrNull() },
            "fontSize" to theme.editorFontSize,
            "tabWidth" to theme.tabWidth,
            "wordWrap" to theme.wordWrap,
            "lineNumbers" to theme.lineNumbers,
            "highlightLine" to theme.highlightCurrentLine,
            "terminalFontSize" to theme.terminalFontSize,
            "formatOnSave" to theme.formatOnSave,
        )
    }

    private fun bodyJson(request: HttpRequest): JsonObject =
        Json.parseObject(request.bodyText()) ?: throw IllegalArgumentException("JSON body expected")

    companion object {
        private const val TAG = "RemoteServer"

        /** `__Host-` cookies must be Secure, host-only and Path=/, so no other site or subdomain can set them. */
        const val COOKIE = "__Host-nf_session"
        private const val MAX_LOG_LINES = 3000
        private const val MAX_DIAGNOSTICS = 500
        private val READ = setOf("GET", "HEAD")
        private val WRITE = setOf("POST")

        /** "Chrome on Windows" from a User-Agent, for the list of trusted browsers. */
        fun browserLabel(userAgent: String?): String {
            val ua = userAgent.orEmpty()
            val browser = when {
                "Edg/" in ua -> "Edge"
                "OPR/" in ua -> "Opera"
                "Firefox/" in ua -> "Firefox"
                "Chrome/" in ua -> "Chrome"
                "Safari/" in ua -> "Safari"
                else -> "Browser"
            }
            val os = when {
                "Windows" in ua -> "Windows"
                "Mac OS X" in ua && "Mobile" !in ua -> "macOS"
                "Android" in ua -> "Android"
                "iPhone" in ua || "iPad" in ua -> "iOS"
                "CrOS" in ua -> "ChromeOS"
                "Linux" in ua -> "Linux"
                else -> null
            }
            return if (os != null) "$browser on $os" else browser
        }
    }
}
