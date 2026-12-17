package io.nativeforge.app.run

import android.content.Context
import android.content.Intent
import io.nativeforge.app.R
import io.nativeforge.app.di.AppContainer
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.toolchain.ElfDynamicInfo
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.runtime.LaunchSpec
import io.nativeforge.core.toolchain.ProgramEnvironment
import io.nativeforge.core.toolchain.ShellSetup
import io.nativeforge.feature.runner.LaunchResult
import io.nativeforge.feature.runner.ProgramLauncher
import io.nativeforge.feature.runner.RunErrors
import io.nativeforge.feature.terminal.ConsoleContract
import io.nativeforge.feature.terminal.ConsoleRequest
import java.io.File

/** Starts built programs in the right host: the terminal for console apps, a runner activity otherwise. */
object ProgramRunner {

    /** @return an error message, or null when the program was started. */
    fun run(context: Context, container: AppContainer, project: Project, builtArtifact: BuildArtifact): String? {
        val artifact = stageIfOutside(context, builtArtifact)
            ?: return context.getString(R.string.run_copy_failed, builtArtifact.file.name)
        return when (project.config.runtime) {
            RuntimeKind.CONSOLE -> {
                artifact.file.setExecutable(true, false)
                startConsole(
                    context,
                    container,
                    ConsoleRequest(
                        title = project.name,
                        workingDirectory = project.root.path,
                        executable = artifact.file.path,
                        arguments = project.config.runArguments,
                        environment = consoleEnvironment(container, artifact),
                        fontSizeSp = container.settings.settings.value.terminalFontSizeSp,
                        performanceOverlay = project.config.performanceOverlay,
                    ),
                )
                null
            }
            else -> (ProgramLauncher.launch(context, launchSpec(context, container, project, artifact)) as? LaunchResult.Unsupported)?.reason
        }
    }

    /**
     * The environment a console program runs with, in the terminal or the remote IDE's: the
     * toolchain's, with system libraries that share a name with Termux's preloaded (see
     * [ProgramEnvironment.console]).
     */
    fun consoleEnvironment(container: AppContainer, artifact: BuildArtifact): Map<String, String> =
        ProgramEnvironment.console(
            container.toolchain.environment(),
            container.abi,
            needed = ElfDynamicInfo.read(artifact.file)?.needed.orEmpty(),
        )

    /** What a runner host needs to start a graphical program (an already staged [artifact]); clears the last start error. */
    fun launchSpec(context: Context, container: AppContainer, project: Project, artifact: BuildArtifact): LaunchSpec {
        val environment = container.toolchain.environment()
        val errorFile = errorFile(context).apply { delete() }
        return LaunchSpec(
            runtime = project.config.runtime,
            program = artifact.file.path,
            preloadLibraries = artifact.runtimeLibraries.map(File::getPath),
            arguments = project.config.runArguments,
            workingDirectory = project.root.path,
            environment = mapOf(
                "HOME" to environment.getValue("HOME"),
                "TMPDIR" to environment.getValue("TMPDIR"),
                RunErrors.ENV to errorFile.path,
            ),
            // Preview the export's display options when running from the IDE.
            orientation = project.config.export.orientation,
            immersive = project.config.export.immersive,
            keepScreenOn = project.config.export.keepScreenOn,
            performanceOverlay = project.config.performanceOverlay,
        )
    }

    /** The reason the last graphical program could not start, if it reported one; clears it. */
    fun consumeStartError(context: Context): String? {
        val file = errorFile(context)
        if (!file.isFile) return null
        return runCatching { file.readText().trim() }.getOrNull().also { file.delete() }?.ifEmpty { null }
    }

    /**
     * Recent log lines of this app, including the program's process (raylib, SDL
     * and SFML log there, and so do native crashes). Android lets an app read its
     * own log without any permission.
     */
    fun readProgramLog(maxLines: Int = 400): List<String> = runCatching {
        val process = ProcessBuilder("logcat", "-d", "-v", "time", "-t", maxLines.toString())
            .redirectErrorStream(true)
            .start()
        process.inputStream.bufferedReader().readLines().also { process.waitFor() }
    }.getOrElse { listOf("Could not read the log: ${it.message}") }

    private fun errorFile(context: Context) = File(context.filesDir, "run/last-error.txt")

    /**
     * Android only runs programs and loads libraries from the app's own storage: shared
     * storage and SD cards are mounted noexec. A program a Make or Ninja build wrote into a
     * project folder there is copied to `files/run/staged/` first (same file name, so a
     * library's soname still matches). Returns the artifact to run, or null if the copy failed.
     */
    fun stageIfOutside(context: Context, artifact: BuildArtifact): BuildArtifact? {
        val dataDir = context.applicationInfo.dataDir.let { File(it).canonicalPath } + File.separator
        if (artifact.file.canonicalPath.startsWith(dataDir)) return artifact
        return runCatching {
            val staged = File(context.filesDir, "run/staged/${artifact.file.name}")
            staged.parentFile?.mkdirs()
            artifact.file.copyTo(staged, overwrite = true)
            staged.setExecutable(true, false)
            artifact.copy(file = staged)
        }.getOrNull()
    }

    /**
     * Runs the tests of a CMake project with CTest, or of a Meson project with `meson test`, in
     * the terminal, in [buildDir] (already built with every target). The toolchain's
     * environment, as for the build: CTest and Python are Termux programs and the test programs
     * live in the build folder, which can run them.
     */
    fun runTests(context: Context, container: AppContainer, project: Project, buildDir: File) {
        val command = ProgramTargets.testCommand(container.buildProject.request(project), buildDir) ?: return
        startConsole(
            context,
            container,
            ConsoleRequest(
                title = context.getString(R.string.run_tests_title, project.name),
                workingDirectory = buildDir.path,
                executable = command.first(),
                arguments = command.drop(1),
                environment = container.toolchain.environment(),
                fontSizeSp = container.settings.settings.value.terminalFontSizeSp,
            ),
        )
    }

    /**
     * Opens the terminal's shell sessions, starting one when none is open. Shells have the
     * toolchain on PATH: Termux's bash when installed (with its relocated profile and the `pkg`
     * command), otherwise Android's sh.
     */
    fun openShell(context: Context, container: AppContainer) {
        val setup = ShellSetup(container.layout)
        runCatching { setup.prepare() }
        val shell = setup.shell()
        val request = ConsoleRequest(
            title = context.getString(R.string.common_terminal),
            workingDirectory = container.layout.homeDir.path,
            shell = shell.executable,
            arguments = shell.arguments,
            environment = container.toolchain.environment() + shell.environment +
                (ShellSetup.APK_ENV to context.applicationInfo.sourceDir),
            fontSizeSp = container.settings.settings.value.terminalFontSizeSp,
        )
        start(context, container, ConsoleContract.shellSessionsIntent(context, request))
    }

    private fun startConsole(context: Context, container: AppContainer, request: ConsoleRequest) =
        start(context, container, ConsoleContract.intent(context, request))

    private fun start(context: Context, container: AppContainer, intent: Intent) {
        // Pinch zoom in the terminal is saved, so Settings shows the size it draws at.
        ConsoleContract.onFontSizeChanged = { size -> container.settings.update { it.withTerminalFontSize(size) } }
        context.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }
}
