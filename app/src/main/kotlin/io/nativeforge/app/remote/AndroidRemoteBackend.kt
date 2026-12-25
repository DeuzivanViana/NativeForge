package io.nativeforge.app.remote

import android.content.Context
import android.os.Build
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb
import io.nativeforge.app.BuildConfig
import io.nativeforge.app.di.AppContainer
import io.nativeforge.app.git.GitCredentialStore
import io.nativeforge.app.run.ProgramRunner
import io.nativeforge.app.ui.workspace.WorkspaceGit
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.codeintel.CodeIntelOptions
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.remote.PtyCommand
import io.nativeforge.core.remote.PtyFactory
import io.nativeforge.core.remote.RemoteBackend
import io.nativeforge.core.remote.RemoteGit
import io.nativeforge.core.remote.RemoteTheme
import io.nativeforge.core.remote.screen.ProgramStream
import io.nativeforge.core.remote.screen.StreamSink
import io.nativeforge.core.toolchain.ShellSetup
import io.nativeforge.core.usecases.asBuildEvents
import io.nativeforge.core.vcs.GitAuthException
import io.nativeforge.core.vcs.GitException
import io.nativeforge.feature.runner.LaunchResult
import io.nativeforge.feature.runner.ProgramLauncher
import java.util.concurrent.ConcurrentHashMap
import kotlinx.coroutines.flow.Flow

/** The remote server's view of the app: the same repository, packages, builds and settings as the screens use. */
class AndroidRemoteBackend(private val context: Context, private val container: AppContainer) : RemoteBackend {
    override val appVersion: String = BuildConfig.VERSION_NAME
    override val deviceName: String =
        if (Build.MODEL.startsWith(Build.MANUFACTURER, ignoreCase = true)) Build.MODEL
        else "${Build.MANUFACTURER.replaceFirstChar { it.uppercase() }} ${Build.MODEL}"

    override suspend fun listProjects(): List<Project> = container.projectRepository.listProjects()

    override suspend fun openProject(key: String): Outcome<Project> = container.projectRepository.open(key)

    override fun templates(): List<ProjectTemplate> = ProjectTemplates.all

    override suspend fun createProject(name: String, template: ProjectTemplate, options: ProjectOptions): Outcome<Project> =
        container.projectRepository.create(name, template, options)

    override suspend fun removeProject(project: Project): Outcome<Unit> =
        if (project.isExternal) container.projectRepository.forget(project) else container.projectRepository.delete(project)

    override suspend fun saveConfig(project: Project, config: ProjectConfig): Outcome<Project> = container.projectRepository.saveConfig(project, config)

    override suspend fun duplicateProject(project: Project): Outcome<Project> =
        container.projectRepository.run { duplicate(project, copyName(project)) }

    /** The steps of the home screen's Clone, with the sign-in saved for the address's host. */
    override suspend fun cloneProject(url: String, name: String): Outcome<Project> {
        val target = when (val dir = container.projectRepository.directoryFor(name)) {
            is Outcome.Success -> dir.value
            is Outcome.Failure -> return dir
        }
        try {
            container.git.clone(url, target, credentials = GitCredentialStore.hostOf(url)?.let(container.gitCredentials::get))
        } catch (e: GitAuthException) {
            return Outcome.Failure(NfError.Validation("The repository is private or does not exist. Clone it on the phone, where you can sign in."))
        } catch (e: GitException) {
            return Outcome.Failure(NfError.Io(e.message ?: "Clone failed", e))
        }
        return container.projectRepository.importNewDirectory(target)
    }

    override val git = RemoteGit(
        client = { container.git },
        identity = { container.settings.settings.value.let { WorkspaceGit.identityOf(it.gitName, it.gitEmail) } },
        credentials = { host -> container.gitCredentials.get(host) },
    )

    override fun isTrusted(project: Project): Boolean = container.projectTrust.isTrusted(project.root)

    override fun trust(project: Project) = container.projectTrust.trust(project.root)

    /** Same steps as the workspace's Build button: update bundled libraries, install missing packages, build. */
    override fun build(project: Project): Flow<BuildEvent> = container.buildProject.build(project).asBuildEvents()

    override fun buildRequest(project: Project) = container.buildProject.request(project)

    /** The same threads and background index as the workspace's clangd, which follow the device's cores and memory. */
    override fun codeIntelOptions() = CodeIntelOptions.forDevice(clangTidy = container.settings.settings.value.clangTidy)

    override fun codeIntelEnabled() = container.settings.settings.value.codeIntelligence

    override fun consoleCommand(project: Project, artifact: BuildArtifact): PtyCommand {
        val staged = ProgramRunner.stageIfOutside(context, artifact) ?: artifact
        staged.file.setExecutable(true, false)
        // Same as a run in the app's terminal, so a program behaves the same in both.
        val start = ProgramRunner.consoleCommand(container, project, staged)
        return PtyCommand(
            executable = start.command.first(),
            arguments = start.command.drop(1),
            workingDirectory = project.root.path,
            environment = start.environment + ("TERM" to "xterm-256color"),
        )
    }

    override fun runOnDevice(project: Project, artifact: BuildArtifact): String? =
        ProgramRunner.run(context, container, project, artifact)

    override fun streamProgram(project: Project, artifact: BuildArtifact, width: Int, height: Int, sink: StreamSink): ProgramStream {
        val staged = ProgramRunner.stageIfOutside(context, artifact)
            ?: throw IllegalStateException("Could not copy ${artifact.file.name} to NativeForge's storage to run it")
        val spec = ProgramRunner.launchSpec(context, container, project, staged)
        val blackScreen = container.remoteAccess.settings.value.blackScreen
        val stream = AndroidProgramStream.open(context, container.logger, width, height, sink, blackScreen) { ProgramRunner.consumeStartError(context) }
        val result = try {
            ProgramLauncher.launch(context, spec, stream.run)
        } catch (e: Exception) {
            stream.stop()
            throw IllegalStateException("Android did not start the program: ${e.message}", e)
        }
        if (result is LaunchResult.Unsupported) {
            stream.stop()
            throw IllegalStateException(result.reason)
        }
        return stream
    }

    override fun shellCommand(): PtyCommand {
        val setup = ShellSetup(container.layout, container.nativeLibraries)
        runCatching { setup.prepare() }
        val shell = setup.shell()
        val start = container.toolchain.execPolicy.prepare(
            listOf(shell.executable) + shell.arguments,
            container.toolchain.environment() + shell.environment +
                (ShellSetup.APK_ENV to context.applicationInfo.sourceDir) + ("TERM" to "xterm-256color"),
        )
        return PtyCommand(
            executable = start.command.first(),
            arguments = start.command.drop(1),
            workingDirectory = container.layout.homeDir.path,
            environment = start.environment,
        )
    }

    override val ptyFactory = PtyFactory { command, rows, columns -> AndroidPty.start(command, rows, columns) }

    private val editorThemes = ConcurrentHashMap<String, String>()

    override fun theme(): RemoteTheme {
        val settings = container.settings.settings.value
        val p = settings.appTheme.palette
        val editorTheme = settings.editor.theme
        val json = editorThemes.getOrPut(editorTheme.id) {
            runCatching { context.assets.open(editorTheme.assetPath).bufferedReader().use { it.readText() } }.getOrDefault("")
        }.ifEmpty { null }
        return RemoteTheme(
            isDark = p.isDark,
            colors = mapOf(
                "bg" to p.background, "panel" to p.panel, "raised" to p.raised, "overlay" to p.overlay, "border" to p.border,
                "text" to p.text, "muted" to p.textMuted, "accent" to p.accent, "on-accent" to p.onAccent,
                "accent-container" to p.accentContainer, "secondary" to p.secondary, "tertiary" to p.tertiary,
                "error" to p.error, "warning" to p.warning, "success" to p.success,
            ).mapValues { (_, color) -> hex(color) },
            editorThemeJson = json,
            editorFontSize = settings.editor.fontSizeSp,
            tabWidth = settings.editor.tabWidth,
            wordWrap = settings.editor.wordWrap,
            lineNumbers = settings.editor.lineNumbers,
            highlightCurrentLine = settings.editor.highlightCurrentLine,
            terminalFontSize = settings.terminalFontSizeSp,
            formatOnSave = settings.formatOnSave,
        )
    }

    private fun hex(color: Color) = "#%06X".format(color.toArgb() and 0xFFFFFF)
}
