package io.nativeforge.app.di

import android.content.Context
import android.util.Log
import io.nativeforge.app.BuildConfig
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.app.settings.SettingsRepository
import io.nativeforge.app.signing.PasswordVault
import io.nativeforge.app.signing.SigningKeyRepository
import io.nativeforge.core.build.BuildExecutor
import io.nativeforge.core.build.BuildService
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.Logger
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.io.StampedCopy
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.license.LicenseCatalog
import io.nativeforge.core.export.studio.StudioProjectExporter
import io.nativeforge.core.export.web.WebExporter
import io.nativeforge.core.export.signing.ApksigSigningEngine
import io.nativeforge.core.export.signing.SigningKeyStore
import io.nativeforge.core.packages.PackageManager
import io.nativeforge.core.packages.install.InstalledPackageDatabase
import io.nativeforge.core.packages.net.UrlConnectionHttpClient
import io.nativeforge.core.packages.source.JsonIndexSource
import io.nativeforge.core.packages.source.PackageSource
import io.nativeforge.core.packages.source.TermuxAptSource
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.ProjectRepository
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.ClangToolchain
import io.nativeforge.core.toolchain.Toolchain
import io.nativeforge.core.toolchain.ToolchainLayout
import io.nativeforge.core.toolchain.WasiToolchain
import io.nativeforge.core.usecases.BuildProjectUseCase
import io.nativeforge.core.usecases.ExportAppUseCase
import io.nativeforge.core.usecases.ExportLicenses
import io.nativeforge.core.usecases.ExportStudioUseCase
import io.nativeforge.core.usecases.ExportWebUseCase
import io.nativeforge.core.usecases.ManagedProjectPackages
import io.nativeforge.core.usecases.ProjectPackages
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.feature.exec.NativeExec
import java.io.File

/**
 * Manual dependency injection: the single place where implementations are
 * chosen. Swap an implementation here (another package source, build system
 * or signer) and every screen picks it up.
 */
class AppContainer(context: Context) {
    private val appContext = context.applicationContext

    val logger: Logger = AndroidLogger

    /** User-visible text for view models and services (see `res/values/strings*.xml`). */
    val strings = AppStrings(appContext)

    /** Dispatchers for every screen and service; heavy work nobody waits for goes to `background`. */
    val dispatchers: DispatcherProvider = AppDispatchers
    val settings = SettingsRepository(appContext)
    /** The architecture this APK was built for (one APK per ABI, see `IdeAbi` in build-logic). */
    val abi: Abi = bundledAbi()
    val layout = ToolchainLayout(appContext.filesDir).also { it.ensureDirectories() }

    /** Where Android extracted the APK's native libraries; null in JVM tests, which have none. */
    val nativeLibraries: File? = appContext.applicationInfo.nativeLibraryDir?.let(::File)

    /** How tools and programs in the app's data start: through the system's linker when Android asks for it. */
    private val execPolicy = NativeExec.policy(appContext)
    val toolchain: Toolchain = ClangToolchain(layout, abi, execPolicy = execPolicy, nativeLibraries = nativeLibraries)

    /** Builds console programs as WebAssembly for the web export (same clang, WASI sysroot). */
    val wasiToolchain by lazy { WasiToolchain(toolchain, layout) }

    /** Cloned, copied and opened projects wait for the user's confirmation before their first build. */
    val projectTrust = io.nativeforge.core.project.ProjectTrust(File(appContext.filesDir, "untrusted-projects.json"))

    val projectRepository: ProjectRepository = FileSystemProjectRepository(
        workspaceRoot = File(appContext.filesDir, "projects").also { it.mkdirs() },
        // Folders opened from shared storage or an SD card, and where they build.
        linkedProjectsFile = File(appContext.filesDir, "linked-projects.json"),
        externalBuildRoot = File(appContext.filesDir, "external-builds"),
        trust = projectTrust,
        dispatchers = dispatchers,
        tabWidth = { settings.settings.value.editor.tabWidth },
    )

    /** Home screen widgets that run projects (app/.../widget); the list lives in private storage. */
    val projectWidgets = io.nativeforge.core.project.widget.ProjectWidgets(
        io.nativeforge.core.project.widget.WidgetBindings(File(appContext.filesDir, "widgets.json")),
        projectRepository,
    )

    private val http = AssetAwareHttpClient(
        appContext.assets::open,
        UrlConnectionHttpClient(userAgent = "NativeForge/${BuildConfig.VERSION_NAME}"),
    )

    /**
     * Package sources in precedence order: the libraries bundled in the APK, the build's
     * optional index, the user's own repositories (Settings › Package repositories), then Termux.
     */
    private fun packageSources(userRepositories: List<String>): List<PackageSource> = buildList {
        // SDL, raylib, SFML, ImGui, Vulkan... ship inside the APK (see packages/build-android-libs.sh).
        add(JsonIndexSource(http, AssetAwareHttpClient.BUNDLED_INDEX, id = BUNDLED_SOURCE_ID, displayName = "NativeForge Android libraries"))
        if (BuildConfig.PACKAGE_INDEX_URL.isNotBlank()) add(JsonIndexSource(http, BuildConfig.PACKAGE_INDEX_URL))
        userRepositories.distinct().filter(::isRepositoryUrl).forEach { url ->
            add(JsonIndexSource(http, url, id = "user:$url", displayName = runCatching { java.net.URI(url).host }.getOrNull() ?: url))
        }
        add(TermuxAptSource(http))
    }

    /** Uses the repositories saved in Settings; the next catalog refresh reads them. */
    fun applyPackageRepositories(urls: List<String>) = packageManager.setSources(packageSources(urls))

    val packageManager = PackageManager(
        sources = packageSources(settings.settings.value.packageRepositories),
        http = http,
        layout = layout,
        database = InstalledPackageDatabase(File(appContext.filesDir, "packages/installed.json")),
        abi = abi,
        logger = logger,
        dispatchers = dispatchers,
    )

    /** How hot the phone is: builds start at a lower CPU priority and streams cap their frame rate when it is hot. */
    val thermal = io.nativeforge.app.device.ThermalMonitor(appContext)

    val buildService = BuildService(
        BuildSystemRegistry.default(),
        BuildExecutor(JvmProcessRunner(priority = { thermal.level.value.buildThreadPriority }, execPolicy = execPolicy)),
        isTrusted = { projectTrust.isTrusted(it.root) },
        dispatchers = dispatchers,
    )

    // Only the Export screen needs these: created on first use, which keeps the app's start short.
    private val apkExporter by lazy { ApkExporter(ApksigSigningEngine()) }
    private val webExporter by lazy { WebExporter() }

    /** The installed packages as the use cases see them (bundled libraries come from the APK's index). */
    val projectPackages: ProjectPackages = ManagedProjectPackages(packageManager, BUNDLED_SOURCE_ID)

    private val isTrusted: (Project) -> Boolean = { projectTrust.isTrusted(it.root) }

    /** Updates libraries, installs missing packages and builds: the Build button, the remote IDE and exports. */
    val buildProject = BuildProjectUseCase(projectPackages, toolchain, isTrusted, buildService::build)

    /** A file of `assets/legal/`: license texts and the privacy text. */
    fun legalText(name: String): String = appContext.assets.open("legal/$name").use { it.readBytes().decodeToString() }

    /** The licenses of everything the app uses (Settings › About › Licenses). */
    val licenseCatalog by lazy { LicenseCatalog.parse(legalText("components.json")) { legalText("texts/$it") } }

    /** The license notices exported programs carry, and which libraries set terms for them. */
    val exportLicenses by lazy { ExportLicenses({ licenseCatalog }, projectPackages) }

    /** Export as an APK or app bundle (Export screen). */
    val exportApp by lazy { ExportAppUseCase(buildProject, isTrusted, exportLicenses::forApp, { apkExporter.export(it) }, dispatchers) }

    /** Export a console program as a web page (Export screen). */
    val exportWeb by lazy {
        ExportWebUseCase(toolchain, { wasiToolchain }, projectPackages, isTrusted, buildService::build, exportLicenses::forWeb, { webExporter.export(it) }, dispatchers)
    }

    /** Export a project as a Gradle project for Android Studio (Export screen). */
    val exportStudio by lazy { ExportStudioUseCase(exportLicenses::forStudio, { StudioProjectExporter().export(it) }, dispatchers) }

    /** The remote web IDE (Remote access screen): trusted browsers, TLS key and server. */
    val remoteAccess: io.nativeforge.app.remote.RemoteAccessManager by lazy { io.nativeforge.app.remote.RemoteAccessManager(appContext, this) }

    /** Git without a git binary; its config files live in the toolchain's home folder. */
    val git: GitClient by lazy { GitClient(layout.homeDir) }

    /** Git user names and tokens by host: in memory, and encrypted on disk only when the user asks. */
    val gitCredentials by lazy {
        io.nativeforge.app.git.GitCredentialStore(
            appContext.getSharedPreferences("git_credentials", android.content.Context.MODE_PRIVATE),
            PasswordVault("nativeforge-git-tokens"),
        )
    }

    companion object {
        /** Source id of the Android-targeted libraries bundled in the APK. */
        const val BUNDLED_SOURCE_ID = "nativeforge-bundled"

        /** Only HTTPS indexes: archives are checked against the index's SHA-256, so the index must not be tampered with. */
        fun isRepositoryUrl(url: String): Boolean =
            runCatching { java.net.URI(url) }.getOrNull()?.let { it.scheme == "https" && !it.host.isNullOrBlank() } == true
    }

    /** The keystore lives in private app storage, which other apps cannot read. */
    val signingKeyStore by lazy { SigningKeyStore(File(appContext.filesDir, "signing/export.p12"), "nativeforge".toCharArray()) }

    /** Keystores the user created or imported (see Export › Signing). */
    val signingKeys by lazy { SigningKeyRepository(File(appContext.filesDir, "signing/keystores"), PasswordVault()) }

    val exportsDirectory: File get() = File(appContext.filesDir, "exports").also { it.mkdirs() }

    private val runtimeTemplate = StampedCopy(appContext.cacheDir, "runtime-template", "apk")
    private val runtimeBundle = StampedCopy(appContext.cacheDir, "runtime-bundle", "zip")
    private val studioProject = StampedCopy(appContext.cacheDir, "studio-template", "zip")

    /**
     * Changes with every installation. The version alone does not: two builds of the same version may carry different
     * templates, and exported programs would then run in a host without the functions they were built for.
     */
    private val installStamp: String by lazy {
        val installed = appContext.packageManager.getPackageInfo(appContext.packageName, 0).lastUpdateTime
        "${BuildConfig.VERSION_CODE}-$installed"
    }

    /** Copies the bundled runtime template APK out of the assets (ZipFile needs a real file). */
    fun runtimeTemplateApk(): File = runtimeTemplate.get(installStamp) { appContext.assets.open("runtime/template.apk") }

    /** The runtime template's app bundle without dex and native libraries (see app/build.gradle.kts). */
    fun runtimeBundleSkeleton(): File = runtimeBundle.get(installStamp) { appContext.assets.open("runtime/bundle-skeleton.zip") }

    /** The files every exported Android Studio project shares (see build-logic's StudioTemplate.kt). */
    fun studioTemplate(): File = studioProject.get(installStamp) { appContext.assets.open("studio-template.zip") }
}

private object AndroidLogger : Logger {
    override fun debug(tag: String, message: String) { Log.d(tag, message) }
    override fun info(tag: String, message: String) { Log.i(tag, message) }
    override fun warn(tag: String, message: String, error: Throwable?) { Log.w(tag, message, error) }
    override fun error(tag: String, message: String, error: Throwable?) { Log.e(tag, message, error) }
}
