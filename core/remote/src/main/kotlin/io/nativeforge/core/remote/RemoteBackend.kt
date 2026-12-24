package io.nativeforge.core.remote

import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.codeintel.CodeIntelOptions
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import io.nativeforge.core.remote.screen.ProgramStream
import io.nativeforge.core.remote.screen.StreamSink
import kotlinx.coroutines.flow.Flow
import java.io.InputStream
import java.io.OutputStream

/**
 * What the remote server needs from the app. The app implements it with its own services
 * (project repository, package manager, build service, settings), so a browser does exactly
 * what the app's screens do, on the same files and toolchain.
 */
interface RemoteBackend {
    /** App version, shown in the browser. */
    val appVersion: String

    /** Device model, shown in the browser's title. */
    val deviceName: String

    suspend fun listProjects(): List<Project>

    suspend fun openProject(key: String): Outcome<Project>

    fun templates(): List<ProjectTemplate>

    suspend fun createProject(name: String, template: ProjectTemplate, options: ProjectOptions): Outcome<Project>

    /** Deletes a workspace project, or forgets an external one (its folder stays). */
    suspend fun removeProject(project: Project): Outcome<Unit>

    /** Writes the project's `nativeforge.json`. */
    suspend fun saveConfig(project: Project, config: ProjectConfig): Outcome<Project>

    /** Copies the project's source into a new workspace project with a free name. */
    suspend fun duplicateProject(project: Project): Outcome<Project>

    /** Clones an HTTPS repository into the workspace; like the app's Clone, nothing in it runs until it is trusted. */
    suspend fun cloneProject(url: String, name: String): Outcome<Project>

    /** The app's git, or null to leave source control out. */
    val git: RemoteGit? get() = null

    /** Installs the project's missing packages, then builds; output arrives as build events. */
    fun build(project: Project): Flow<BuildEvent>

    /**
     * False for a project that came from outside the IDE and whose build the user has not
     * confirmed yet ([io.nativeforge.core.project.ProjectTrust]).
     */
    fun isTrusted(project: Project): Boolean = true

    /** The user confirmed, in the browser, that they trust [project]'s build scripts. */
    fun trust(project: Project) {}

    /** The request clangd's compilation database is written from. */
    fun buildRequest(project: Project): BuildRequest

    fun codeIntelOptions(): CodeIntelOptions

    /** False when the user turned code intelligence off in the app. */
    fun codeIntelEnabled(): Boolean

    /** Command that runs a console program in a terminal. */
    fun consoleCommand(project: Project, artifact: BuildArtifact): PtyCommand

    /**
     * Starts a graphical program on the phone's screen.
     * @return null when started, otherwise why it could not start.
     */
    fun runOnDevice(project: Project, artifact: BuildArtifact): String?

    /**
     * Starts a graphical program on an off-screen display of [width] x [height] pixels and
     * sends its picture to [sink]. Throws [IllegalStateException] with a message for the user
     * when this phone cannot do it.
     */
    fun streamProgram(project: Project, artifact: BuildArtifact, width: Int, height: Int, sink: StreamSink): ProgramStream

    /** The interactive shell of the app's terminal. */
    fun shellCommand(): PtyCommand

    /** Starts processes attached to a pseudo-terminal. */
    val ptyFactory: PtyFactory

    /** The app's current look: palette, editor theme and editor preferences. */
    fun theme(): RemoteTheme
}

/** Colors and editor preferences the web UI applies so it looks like the app. */
data class RemoteTheme(
    val isDark: Boolean,
    /** CSS custom properties without the leading dashes, e.g. "bg" to "#282c34". */
    val colors: Map<String, String>,
    /** The editor theme's TextMate JSON (VS Code theme format), or null. */
    val editorThemeJson: String?,
    val editorFontSize: Float,
    val tabWidth: Int,
    val wordWrap: Boolean,
    val lineNumbers: Boolean,
    val highlightCurrentLine: Boolean,
    val terminalFontSize: Int,
    /** Run clang-format on C/C++ files when saving. */
    val formatOnSave: Boolean = false,
)

/** A process to start in a pseudo-terminal. */
data class PtyCommand(
    val executable: String,
    val arguments: List<String>,
    val workingDirectory: String,
    val environment: Map<String, String>,
) {
    /**
     * The argument array passed to the PTY helper, starting with the full [executable] path as a
     * shell would pass it. An embedded Python (Cython `--embed`) derives `sys.executable` from
     * argv[0]; with a bare name it is empty, and CPython on Android then sends `print()` to logcat.
     */
    fun argv(): List<String> = listOf(executable) + arguments
}

fun interface PtyFactory {
    fun start(command: PtyCommand, rows: Int, columns: Int): Pty
}

/** A running process on a pseudo-terminal: [output] is what it prints, [input] its keyboard. */
interface Pty {
    val output: InputStream
    val input: OutputStream
    fun resize(rows: Int, columns: Int)

    /** Blocks until the process exits; returns its exit status. */
    fun waitFor(): Int

    /** Hangs up the terminal (SIGHUP to the process group) and releases it. */
    fun close()
}
