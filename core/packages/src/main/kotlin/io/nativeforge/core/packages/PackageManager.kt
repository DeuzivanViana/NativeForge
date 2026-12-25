package io.nativeforge.core.packages

import io.nativeforge.core.common.Logger
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.NoOpLogger
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.outcomeOf
import io.nativeforge.core.packages.install.ArchiveExtractor
import io.nativeforge.core.packages.install.Checksums
import io.nativeforge.core.packages.install.InstalledPackageDatabase
import io.nativeforge.core.packages.install.PackageLicense
import io.nativeforge.core.packages.install.PrefixRelocator
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.InstalledPackage
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.net.DownloadLimits
import io.nativeforge.core.packages.net.HttpClient
import io.nativeforge.core.packages.net.SizeLimitException
import io.nativeforge.core.packages.source.PackageSource
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.CodeGenerator
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.toolchain.ToolchainLayout
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.channelFlow
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.async
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.File

/**
 * Facade over package sources, dependency resolution and installation.
 *
 * Sources are queried in order; when two sources publish the same package
 * name, the first one wins. Put the most specific source (Android-targeted
 * libraries) before general ones (Termux).
 */
class PackageManager(
    sources: List<PackageSource>,
    private val http: HttpClient,
    private val layout: ToolchainLayout,
    private val database: InstalledPackageDatabase,
    private val abi: Abi,
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
    private val logger: Logger = NoOpLogger,
    private val extractor: ArchiveExtractor = ArchiveExtractor(),
) {
    /**
     * Sources in precedence order. Replaced by [setSources] when the user edits their
     * package repositories; the next [refresh] reads the new list.
     */
    @Volatile private var sources: List<PackageSource> = sources

    fun setSources(sources: List<PackageSource>) {
        this.sources = sources
        val ids = sources.map { it.id }.toSet()
        loadedSources = loadedSources intersect ids
        _catalog.value = _catalog.value.filter { it.sourceId in ids }
    }

    private val mutex = Mutex()
    private val _catalog = MutableStateFlow<List<PackageInfo>>(emptyList())
    private val _installed = MutableStateFlow<List<InstalledPackage>>(emptyList())

    /** Packages available from every source, after the last [refresh]. */
    val catalog: StateFlow<List<PackageInfo>> = _catalog.asStateFlow()
    /**
     * Installed packages. Changes once at the end of every install, update or uninstall (also
     * one that failed half-way), so screens can follow it instead of polling the disk: the
     * editor restarts clangd when a project's libraries become available.
     */
    val installed: StateFlow<List<InstalledPackage>> = _installed.asStateFlow()

    /**
     * Sources whose index is in [catalog]. The catalog can hold only some of them, e.g.
     * just the bundled index after [refreshSource] at start-up, so a non-empty catalog
     * does not mean every package is known.
     */
    @Volatile private var loadedSources: Set<String> = emptySet()

    /** Why sources failed in the last [refresh], one line per source. */
    @Volatile private var lastFailures: List<String> = emptyList()

    /** True once every source's index has been read successfully. */
    val allSourcesLoaded: Boolean get() = sources.all { it.id in loadedSources }

    private val downloadDir get() = File(layout.filesDir, "cache/packages")

    suspend fun loadInstalled() = withContext(dispatchers.io) {
        mutex.withLock {
            val all = database.all()
            if (!linksRepaired) {
                linksRepaired = true
                runCatching { repairTermuxLinks(all) }.onFailure { logger.warn(TAG, "Could not fix package links", it) }
            }
            _installed.value = all
        }
    }

    /** Set once [repairTermuxLinks] ran in this process. */
    @Volatile private var linksRepaired = false

    /**
     * Packages installed before links were relocated still have links into Termux's own folder
     * (`/data/data/com.termux/files`), which belongs to the Termux app when it is installed too.
     * Only links are checked: text files were already relocated at install time.
     */
    private fun repairTermuxLinks(packages: List<InstalledPackage>) {
        val relocator = PrefixRelocator(ToolchainLayout.TERMUX_FILES, layout.filesDir.path)
        val fixed = packages.filter { it.info.target == InstallTarget.PREFIX }
            .sumOf { relocator.relinkAll(File(it.root), it.files) }
        if (fixed > 0) logger.info(TAG, "Pointed $fixed package links at the app's own folder")
    }

    /** Downloads every source index. Sources that fail are skipped and reported. */
    suspend fun refresh(): Outcome<List<PackageInfo>> = withContext(dispatchers.io) {
        val merged = LinkedHashMap<String, PackageInfo>()
        val failures = mutableListOf<String>()
        val loaded = mutableSetOf<String>()
        sources.forEach { source ->
            try {
                source.fetchIndex(abi).forEach { merged.putIfAbsent(it.name, it) }
                loaded += source.id
            } catch (e: CancellationException) {
                // Cancelled (the screen closed): not a failed source, and the catalog stays as it was.
                throw e
            } catch (e: Exception) {
                logger.warn(TAG, "Index refresh failed for ${source.id}", e)
                failures += "${source.displayName}: ${e.message ?: e.javaClass.simpleName}"
                // Keep what an earlier refresh of this source found.
                if (source.id in loadedSources) {
                    _catalog.value.filter { it.sourceId == source.id }.forEach { merged.putIfAbsent(it.name, it) }
                    loaded += source.id
                }
            }
        }
        loadedSources = loaded
        lastFailures = failures
        _catalog.value = merged.values.sortedBy { it.name }
        if (merged.isEmpty() && failures.isNotEmpty()) {
            Outcome.Failure(NfError.Network("Could not load package lists:\n" + failures.joinToString("\n")))
        } else {
            Outcome.Success(_catalog.value)
        }
    }

    /**
     * Re-reads a single source, e.g. the index bundled in the app, which needs no
     * network. Other sources keep their last result and their precedence.
     */
    suspend fun refreshSource(sourceId: String) = withContext(dispatchers.io) {
        val source = sources.firstOrNull { it.id == sourceId } ?: return@withContext
        val fresh = try {
            source.fetchIndex(abi)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            logger.warn(TAG, "Index refresh failed for $sourceId", e)
            return@withContext
        }
        val merged = LinkedHashMap<String, PackageInfo>()
        sources.forEach { s ->
            val entries = if (s.id == sourceId) fresh else _catalog.value.filter { it.sourceId == s.id }
            entries.forEach { merged.putIfAbsent(it.name, it) }
        }
        loadedSources = loadedSources + sourceId
        _catalog.value = merged.values.sortedBy { it.name }
    }

    /**
     * Installed isolated packages whose source now publishes a different build
     * (new version or new archive), for example after an app update ships
     * rebuilt bundled libraries. Install metadata (link flags...) is stored at
     * install time, so such packages must be reinstalled to pick up fixes.
     */
    fun outdatedPackages(sourceId: String? = null): List<String> {
        val catalog = _catalog.value.associateBy { it.name }
        return _installed.value.filter { installed ->
            val info = installed.info
            val available = catalog[info.name] ?: return@filter false
            info.target == InstallTarget.ISOLATED &&
                available.sourceId == info.sourceId &&
                (sourceId == null || info.sourceId == sourceId) &&
                (available.version != info.version || (available.sha256 != null && !available.sha256.equals(info.sha256, ignoreCase = true)))
        }.map { it.info.name }
    }

    /**
     * Reinstalls the installed packages of [sourceId] whose source now publishes another build
     * (see [outdatedPackages]), e.g. the libraries bundled in the app after an app update.
     *
     * @return the names of the updated packages; empty when none was outdated or the update failed.
     */
    suspend fun updateOutdated(sourceId: String): List<String> {
        refreshSource(sourceId)
        val outdated = outdatedPackages(sourceId)
        if (outdated.isEmpty()) return emptyList()
        var failed = false
        update(outdated).collect { if (it is InstallEvent.Failed) failed = true }
        return if (failed) emptyList() else outdated
    }

    fun isInstalled(name: String): Boolean = _installed.value.any { it.info.name == name }

    /** Reinstalls [names] from their current source entries. */
    fun update(names: List<String>): Flow<InstallEvent> = install(names, reinstall = names.toSet())

    /**
     * Installs [names] and their dependencies, emitting progress. Packages in
     * [reinstall] are installed again even when present.
     */
    fun install(names: List<String>, reinstall: Set<String> = emptySet()): Flow<InstallEvent> = channelFlow {
        // Another install (an update of the bundled libraries at start-up, a build) holds the
        // lock: say so, instead of looking as if nothing happened.
        if (mutex.isLocked) send(InstallEvent.Preparing("Waiting for another installation to finish…"))
        mutex.withLock {
            val plan = try {
                val skip = database.names() - reinstall
                // Libraries bundled in the APK need no package list from the network: when the
                // sources read so far (the bundled index first) provide everything, use them.
                resolveFromLoadedSources(names, skip) ?: run {
                    send(InstallEvent.Preparing("Downloading the package lists…"))
                    // Every source must be read: the catalog may only hold the bundled index.
                    if (!allSourcesLoaded) refresh()
                    try {
                        DependencyResolver(_catalog.value).resolve(names, skip)
                    } catch (e: DependencyResolutionException) {
                        // A package list may be stale or have failed earlier; read them again once.
                        refresh()
                        DependencyResolver(_catalog.value).resolve(names, skip)
                    }
                }
            } catch (e: DependencyResolutionException) {
                val failures = lastFailures
                send(
                    InstallEvent.Failed(
                        if (failures.isEmpty()) {
                            NfError.NotFound(e.message.orEmpty())
                        } else {
                            NfError.Network("Could not download the package list. Check the internet connection and retry.\n" + failures.joinToString("\n"))
                        },
                    ),
                )
                return@withLock
            }
            send(InstallEvent.Resolved(plan))
            // Checked archives not extracted yet; whatever is left when this ends (a failure, the
            // screen closed) is deleted, instead of tens of MB staying in the cache.
            val downloaded = java.util.concurrent.ConcurrentHashMap.newKeySet<File>()
            try { coroutineScope {
                // Archives download (and are checked) a few at a time while earlier ones are
                // extracted, which keeps the network busy. Extraction stays in dependency order.
                val slots = Semaphore(PARALLEL_DOWNLOADS)
                val archives = plan.map { pkg ->
                    async {
                        slots.withPermit {
                            outcomeOf(errorFactory = { NfError.Io("Failed to install ${pkg.name}: ${it.message}", it) }) {
                                download(pkg, emit = { event -> send(event) }, progress = { event -> trySend(event) }).also { downloaded += it }
                            }
                        }
                    }
                }
                for ((index, pkg) in plan.withIndex()) {
                    val result = when (val archive = archives[index].await()) {
                        is Outcome.Success -> outcomeOf(errorFactory = { NfError.Io("Failed to install ${pkg.name}: ${it.message}", it) }) {
                            send(InstallEvent.Extracting(pkg))
                            extract(pkg, archive.value) { event -> trySend(event) }
                        }
                        is Outcome.Failure -> archive
                    }
                    if (result is Outcome.Failure) {
                        archives.forEach { it.cancel() }
                        // Packages extracted before the failure are installed: publish them, so
                        // an open project sees their headers without waiting for another install.
                        _installed.value = database.all()
                        send(InstallEvent.Failed(result.error))
                        return@coroutineScope
                    }
                    send(InstallEvent.Installed(pkg))
                }
                _installed.value = database.all()
                send(InstallEvent.Completed)
            } } finally {
                downloaded.forEach { it.delete() }
            }
        }
    }.flowOn(dispatchers.io)

    /**
     * Resolves [names] with the sources read so far, when they are the first sources in
     * precedence order (normally just the bundled index). No later source can take a package
     * from them, so the plan is the same one a full refresh would give. Null when that is not
     * possible or something is missing: then every source must be read.
     */
    private fun resolveFromLoadedSources(names: List<String>, installed: Set<String>): List<PackageInfo>? {
        val leading = sources.takeWhile { it.id in loadedSources }.map { it.id }.toSet()
        if (leading.isEmpty()) return null
        val catalog = _catalog.value.filter { it.sourceId in leading }
        return try {
            DependencyResolver(catalog).resolve(names, installed)
        } catch (e: DependencyResolutionException) {
            null
        }
    }

    suspend fun uninstall(name: String): Outcome<Unit> = withContext(dispatchers.io) {
        mutex.withLock {
            val pkg = database.get(name) ?: return@withLock Outcome.Failure(NfError.NotFound("$name is not installed"))
            outcomeOf(errorFactory = { NfError.Io("Could not uninstall $name: ${it.message}", it) }) {
                val root = File(pkg.root)
                // First the record, then the files: an app killed (or a disk full) in between leaves
                // some unused files, not a package that looks installed and is not there.
                database.remove(name)
                pkg.files.sortedByDescending { it.length }.forEach { File(root, it).delete() }
                if (pkg.info.target == InstallTarget.ISOLATED) SafeFiles.deleteTree(root) // packages hold links: never follow them out
                _installed.value = database.all()
            }
        }
    }

    /**
     * Build inputs for the given installed packages and the installed packages
     * they depend on, dependencies first (e.g. sdl3 before sdl3-image). Link
     * steps use the reverse order so static libraries resolve correctly.
     */
    fun nativeDependencies(names: List<String>): List<NativeDependency> {
        val installedByName = _installed.value.associateBy { it.info.name }
        val ordered = LinkedHashMap<String, InstalledPackage>()
        val visiting = HashSet<String>()
        fun visit(name: String) {
            val pkg = installedByName[name] ?: return
            if (name in ordered || !visiting.add(name)) return
            pkg.info.depends.forEach { clause ->
                clause.split('|').map(DependencyResolver::packageName).firstOrNull { it in installedByName }?.let(::visit)
            }
            ordered[name] = pkg
        }
        names.forEach(::visit)
        // Termux base packages (libc++, zlib...) are part of the toolchain prefix, not build inputs.
        return ordered.values.filter { it.info.target == InstallTarget.ISOLATED || it.info.name in names }.map { it.toNativeDependency() }
    }

    /** License files of the installed packages among [names]. Reads them from the disk. */
    fun licenses(names: List<String>): List<PackageLicense> {
        val installed = _installed.value.associateBy { it.info.name }
        return names.mapNotNull { installed[it] }.map(PackageLicense::of)
    }

    /**
     * Downloads [pkg]'s archive and checks its SHA-256. Progress goes to [progress] (which must
     * not block: it is called from the download loop), at most about once per percent.
     */
    private suspend fun download(pkg: PackageInfo, emit: suspend (InstallEvent) -> Unit, progress: (InstallEvent) -> Unit): File {
        // Names and versions come from an index: keep them from naming a path ("../", "/").
        val safeName = "${pkg.name}_${pkg.version}".replace(Regex("[^A-Za-z0-9._+~-]"), "_").trimStart('.')
        val archive = File(downloadDir, "$safeName.${pkg.format.name.lowercase()}")
        emit(InstallEvent.Downloading(pkg, 0, pkg.sizeBytes))
        // The archive is only checked once complete, so a server sending more than the index
        // announced (a broken mirror, a captive portal page that never ends) is cut off here
        // instead of filling the phone's storage.
        val limit = DownloadLimits.maxArchiveBytes(pkg.sizeBytes)
        val throttle = DownloadLimits.ProgressThrottle(pkg.sizeBytes)
        try {
            http.download(pkg.downloadUrl, archive) { read, total ->
                if (read > limit) throw SizeLimitException("The archive of ${pkg.name}", limit)
                if (throttle.shouldReport(read, total)) progress(InstallEvent.Downloading(pkg, read, total ?: pkg.sizeBytes))
            }
        } catch (e: Throwable) {
            archive.delete()
            throw e
        }
        emit(InstallEvent.Downloading(pkg, archive.length(), archive.length()))

        // Every source gives a SHA-256 (fetched over HTTPS or from the APK); nothing unchecked is installed.
        val expected = pkg.sha256?.takeIf { it.isNotBlank() }
        if (expected == null || !Checksums.sha256(archive).equals(expected, ignoreCase = true)) {
            archive.delete()
            error(if (expected == null) "${pkg.name} has no SHA-256 in its index" else "Checksum mismatch for ${pkg.name}")
        }
        return archive
    }

    /**
     * Unpacks a checked archive from [download] and records the package as installed. Progress goes
     * to [progress] at most about once per percent: the compiler's packages take many seconds.
     */
    private fun extract(pkg: PackageInfo, archive: File, progress: (InstallEvent) -> Unit) {
        val root = installRoot(pkg)
        val isolated = pkg.target == InstallTarget.ISOLATED
        // An isolated package starts from an empty directory (a killed install may have left
        // files). While a reinstall runs, or when it fails, the package is not installed: left in
        // the list, it would look installed (and up to date) without its headers.
        if (isolated) {
            if (database.get(pkg.name) != null) database.remove(pkg.name)
            SafeFiles.deleteTree(root)
        }
        val strip = pkg.stripPrefix.trim('/').let { if (it.isEmpty()) "" else "$it/" }
        val size = archive.length()
        val throttle = DownloadLimits.ProgressThrottle(size)
        val onRead = { read: Long -> if (throttle.shouldReport(read, size)) progress(InstallEvent.Unpacking(pkg, read, size)) }
        val files = try {
            extractor.extract(archive, pkg.format, root, onRead) { path ->
                when {
                    strip.isEmpty() -> path
                    path.startsWith(strip) -> path.removePrefix(strip)
                    else -> null // Entries outside the package prefix are not installed.
                }
            }
        } catch (e: Exception) {
            if (isolated) SafeFiles.deleteTree(root)
            throw e
        }
        if (pkg.target == InstallTarget.PREFIX) {
            // Scripts name Termux's home too (`.../files/home/.termux`), so map the whole files dir.
            PrefixRelocator(ToolchainLayout.TERMUX_FILES, layout.filesDir.path).relocate(root, files)
        }
        database.put(InstalledPackage(pkg, root.path, files, System.currentTimeMillis()))
        archive.delete()
    }

    private fun installRoot(pkg: PackageInfo): File = when (pkg.target) {
        InstallTarget.PREFIX -> layout.prefix
        InstallTarget.ISOLATED -> {
            require(PackageInfo.isValidName(pkg.name)) { "'${pkg.name}' is not a package name" }
            File(layout.androidLibrariesDir, pkg.name)
        }
    }

    private fun InstalledPackage.toNativeDependency(): NativeDependency {
        val root = File(this.root)
        val build = info.build
        // Paths come from the package's index: only what lies inside its own folder counts. A
        // runtime library goes into exported apps, and a generator is a program run on the phone.
        fun inside(paths: List<String>) = paths.mapNotNull { SafeFiles.resolveInside(root, it) }
        return NativeDependency(
            name = info.name,
            includeDirectories = if (info.target == InstallTarget.ISOLATED) inside(build.includeDirs) else emptyList(),
            libraryDirectories = if (info.target == InstallTarget.ISOLATED) inside(build.libDirs) else emptyList(),
            linkLibraries = build.linkLibraries,
            compileFlags = build.compileFlags,
            linkFlags = build.linkFlags,
            cmakePrefixes = if (info.target == InstallTarget.ISOLATED) listOf(root) else emptyList(),
            runtimeLibraries = inside(build.runtimeLibraries),
            generators = if (info.target == InstallTarget.ISOLATED) {
                build.generators.mapNotNull { gen ->
                    SafeFiles.resolveInside(root, gen.program)?.let { CodeGenerator(gen.inputExtension, it, gen.arguments, gen.output) }
                }
            } else {
                emptyList()
            },
            tools = if (info.target == InstallTarget.ISOLATED) {
                build.tools.mapNotNull { (name, path) -> SafeFiles.resolveInside(root, path)?.let { name to it } }.toMap()
            } else {
                emptyMap()
            },
        )
    }

    private companion object {
        const val TAG = "PackageManager"

        /** Downloads at the same time; more rarely helps on a phone's connection. */
        const val PARALLEL_DOWNLOADS = 3
    }
}
