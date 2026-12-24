package io.nativeforge.app

import android.app.ActivityManager
import android.content.Context
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import io.nativeforge.app.remote.AndroidRemoteBackend
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.codeintel.ClangFormatter
import io.nativeforge.core.codeintel.ClangdSession
import io.nativeforge.core.codeintel.CodeIntelOptions
import io.nativeforge.core.codeintel.FormatStyle
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.remote.PtyCommand
import io.nativeforge.core.toolchain.ClangToolchain
import io.nativeforge.core.toolchain.ShellSetup
import io.nativeforge.app.run.ProgramRunner
import io.nativeforge.feature.exec.NativeExec
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File
import java.io.IOException
import kotlin.concurrent.thread
import kotlin.test.assertContains
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

/**
 * Installs the toolchain and builds and runs programs from inside the app's own process, where
 * Android's rule about executing downloaded files applies (`adb shell` and `run-as` are exempt).
 * Needs a device and the network. For the preview's target SDK:
 * `./gradlew :app:connectedX86_64DebugAndroidTest -Pnativeforge.debugAsPreview=true`.
 */
@RunWith(AndroidJUnit4::class)
class ProgramExecutionTest {
    private val context: Context = InstrumentationRegistry.getInstrumentation().targetContext
    private val container = (context.applicationContext as NativeForgeApplication).container
    private val backend = AndroidRemoteBackend(context, container)

    /** The packages stay installed between tests, as they do for a user. */
    @Before
    fun installToolchain() = runBlocking {
        container.packageManager.loadInstalled()
        val wanted = ClangToolchain.REQUIRED_PACKAGES + ShellSetup.ESSENTIAL_PACKAGES
        val missing = wanted.filterNot(container.packageManager::isInstalled)
        if (missing.isEmpty()) return@runBlocking
        val events = container.packageManager.install(missing).toList()
        assertNull(events.filterIsInstance<InstallEvent.Failed>().firstOrNull()?.error?.message)
        container.toolchain.prepare()
    }

    @Test
    fun androidRefusesDirectExecutionWhenTheLinkerIsUsed() {
        val command = listOf(container.toolchain.cCompiler.path, "--version")
        if (NativeExec.needsLinker(context)) {
            val error = assertFailsWith<IOException> { ProcessBuilder(command).start() }
            assertContains(error.message.orEmpty(), "Permission denied")
        }
        assertContains(run(command), "clang version")
    }

    @Test
    fun everyBuildSystemBuildsAProgramThatRuns() {
        for (system in listOf(BuildSystemKind.SINGLE, BuildSystemKind.CMAKE, BuildSystemKind.MAKE, BuildSystemKind.NINJA, BuildSystemKind.MESON)) {
            for (language in Language.entries) {
                val project = project("run-${system.name}-${language.name}".lowercase(), "console", system, language)
                File(project.root, "src").walkTopDown().first { it.name.startsWith("main.") }.writeText(PROGRAM)
                val output = run(backend.consoleCommand(project, build(project)))
                assertContains(output, "hello from nativeforge", message = "$system $language")
                // The program sees itself, not the linker that maps it.
                assertContains(output, "exe=${container.layout.filesDir.canonicalPath}", message = "$system $language")
            }
        }
    }

    @Test
    fun theTerminalRunsInstalledPrograms() {
        val shell = backend.shellCommand()
        assertTrue(shell.arguments.any { it.endsWith("/bash") } || shell.executable.endsWith("/bash"), "bash is the shell: $shell")
        val script = File(container.layout.homeDir, "tool.sh").apply {
            writeText("#!${container.layout.binDir}/bash\necho \"script \$1\"\n")
            setExecutable(true)
        }
        // A pipeline, a link (clang++), a script, a tool that starts another, and the package manager.
        val commands = "clang++ --version | head -n 1; ${script.path} works; echo x | xargs -I{} env echo xargs-{}; " +
            "find ${script.path} -exec cat {} \\; | grep -c script; pkg list-installed | grep -m1 '^clang'; echo end=\$?"
        val output = run(shell.copy(arguments = shell.arguments + listOf("-i", "-c", commands)))
        for (expected in listOf("clang version", "script works", "xargs-x", "end=0")) assertContains(output, expected)
    }

    @Test
    fun clangdAndClangFormatStart() {
        val project = project("intel", "console", BuildSystemKind.SINGLE, Language.CPP)
        ClangdSession.start(container.buildProject.request(project), CodeIntelOptions(backgroundIndex = false), timeoutMillis = 60_000).stop()
        val toolchain = container.toolchain
        val formatter = ClangFormatter(toolchain.clangFormat, toolchain.environment(), execPolicy = toolchain.execPolicy)
        val source = File(project.root, "src/main.cpp")
        assertTrue(formatter.format("int  main( ){return 0;}", source, project.root, FormatStyle.entries.first(), 4).isNotEmpty())
    }

    @Test
    fun aFullScreenProgramKeepsRunning() {
        val project = project("cube", "gles-cube", BuildSystemKind.SINGLE, null)
        val artifact = build(project)
        ActivityScenario.launch(MainActivity::class.java).use {
            assertNull(ProgramRunner.run(context, container, project, artifact))
            val activities = context.getSystemService(ActivityManager::class.java)
            fun running() = activities.runningAppProcesses.orEmpty().any { it.processName.endsWith(":runner") }
            assertTrue(waitFor(20_000) { running() }, "the program's process started")
            Thread.sleep(5_000)
            assertNull(ProgramRunner.consumeStartError(context))
            assertTrue(running(), "the program is still running")
        }
    }

    @Test
    fun remoteAccessStarts() {
        ActivityScenario.launch(MainActivity::class.java).use {
            val remote = container.remoteAccess
            remote.start()
            // Without a network there is nothing to serve on, which the state says; a crash or a refusal by Android fails here.
            assertTrue(waitFor(30_000) { remote.state.value.running || remote.state.value.error != null }, "the service answered")
            remote.stop()
        }
    }

    @Test
    fun aaDiagnose() {
        val bin = container.layout.binDir
        fun attempt(label: String, tool: String, vararg args: String, change: (Map<String, String>) -> Map<String, String> = { it }) {
            val start = container.toolchain.execPolicy.prepare(listOf(File(bin, tool).path) + args, container.toolchain.environment())
            val process = ProcessBuilder(start.command).redirectErrorStream(true).apply { environment().putAll(change(start.environment)); if ("LD_PRELOAD" !in change(start.environment)) environment().remove("LD_PRELOAD") }.start()
            val out = process.inputStream.bufferedReader().readText()
            val code = process.waitFor()
            android.util.Log.e("NFDIAG", "$label $tool => $code")
            if (code != 0) out.lines().take(60).forEach { android.util.Log.e("NFDIAG", "  | $it") }
        }
        for (tool in listOf("clang", "clang-format", "ld.lld", "cmake", "ninja", "make", "ccache", "clangd")) {
            attempt("preload", tool, "--version")
            attempt("linker-only", tool, "--version") { it - "LD_PRELOAD" }
            attempt("preload-noself", tool, "--version") { it - "NF_SELF_EXE" }
        }
    }

    private fun project(name: String, template: String, system: BuildSystemKind, language: Language?): Project = runBlocking {
        val chosen = assertNotNull(ProjectTemplates.byId(template))
        val options = chosen.defaultOptions().let { it.copy(buildSystem = system, language = language ?: it.language) }
        val fresh = if (language == null) options else ProjectOptions(language, buildSystem = system)
        container.projectRepository.open(name).getOrNull()?.let { container.projectRepository.delete(it) }
        val created = container.projectRepository.create(name, chosen, fresh)
        assertNotNull(created.getOrNull(), created.errorOrNull()?.message)
    }

    private fun build(project: Project): BuildArtifact = runBlocking {
        val events = backend.build(project).toList()
        val log = events.filterIsInstance<BuildEvent.Output>().joinToString("\n") { it.line }
        val result = events.filterIsInstance<BuildEvent.Finished>().lastOrNull()?.result
        assertNotNull(result?.takeIf { it.success }?.artifact, "${project.name} did not build:\n$log\n${events.takeLast(3)}")
    }

    /** Runs a tool the way builds do, without a terminal. */
    private fun run(command: List<String>): String {
        val start = container.toolchain.execPolicy.prepare(command, container.toolchain.environment())
        val process = ProcessBuilder(start.command).redirectErrorStream(true).apply { environment().putAll(start.environment) }.start()
        val output = process.inputStream.bufferedReader().readText()
        assertEquals(0, process.waitFor(), output)
        return output
    }

    /** Runs [command] on a real terminal and returns what it printed. */
    private fun run(command: PtyCommand): String {
        val pty = backend.ptyFactory.start(command, 40, 200)
        val output = StringBuffer()
        // Reading a terminal fails, instead of ending, once its program is gone.
        val reader = thread { runCatching { pty.output.reader().forEachLine { output.appendLine(it) } } }
        val watchdog = thread(isDaemon = true) { runCatching { Thread.sleep(120_000); pty.close() } }
        pty.waitFor()
        reader.join(5_000)
        watchdog.interrupt()
        pty.close()
        return output.toString()
    }

    private fun waitFor(millis: Long, condition: () -> Boolean): Boolean {
        val end = System.currentTimeMillis() + millis
        while (System.currentTimeMillis() < end) {
            if (condition()) return true
            Thread.sleep(250)
        }
        return condition()
    }

    private companion object {
        const val PROGRAM = """
#include <limits.h>
#include <stdio.h>
#include <unistd.h>
int main(void) {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[n > 0 ? n : 0] = 0;
    printf("hello from nativeforge\nexe=%s\n", exe);
    return 0;
}
"""
    }
}
