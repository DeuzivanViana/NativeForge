package io.nativeforge.app

import java.io.ByteArrayOutputStream
import android.app.ActivityManager
import android.content.Context
import android.os.Build
import android.os.Environment
import android.os.ParcelFileDescriptor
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
import io.nativeforge.app.storage.DeviceFolders
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.usecases.AppExportEvent
import io.nativeforge.core.usecases.ExportAppUseCase
import io.nativeforge.feature.exec.NativeExec
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File
import java.io.IOException
import java.util.jar.JarFile
import kotlin.concurrent.thread
import kotlin.test.assertContains
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertIs
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

/**
 * Installs the toolchain and builds and runs programs from inside the app's own process, where
 * Android's rule about executing downloaded files applies (`adb shell` and `run-as` are exempt).
 * Needs a device and the network: `./gradlew :app:connectedX86_64DebugAndroidTest`.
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
        val commands = "clang++ --version | head -n 1; cmake --version | head -n 1; ${script.path} works; echo x | xargs -I{} env echo xargs-{}; " +
            "find ${script.path} -exec cat {} \\; | grep -c script; pkg list-installed | grep -m1 '^clang'; echo end=\$?"
        val output = run(shell.copy(arguments = shell.arguments + listOf("-i", "-c", commands)))
        for (expected in listOf("clang version", "cmake version", "script works", "xargs-x", "end=0")) assertContains(output, expected)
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

    /** A project in a folder of the phone, with the access that DeviceFolders asks for. */
    @Test
    fun aProjectInSharedStorageBuildsAndRuns() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            shell("appops set ${context.packageName} MANAGE_EXTERNAL_STORAGE allow")
        } else {
            for (permission in DeviceFolders.PERMISSIONS) shell("pm grant ${context.packageName} $permission")
        }
        assertTrue(waitFor(5_000) { DeviceFolders.hasStorageAccess(context) }, "access to files")
        @Suppress("DEPRECATION")
        val parent = File(Environment.getExternalStorageDirectory(), "Documents/nf-test").apply { deleteRecursively(); mkdirs() }
        try {
            val template = assertNotNull(ProjectTemplates.byId("console"))
            val project = runBlocking {
                val created = container.projectRepository.create("shared", template, ProjectOptions(Language.C, buildSystem = BuildSystemKind.CMAKE), parent)
                assertNotNull(created.getOrNull(), created.errorOrNull()?.message)
            }
            assertTrue(project.isExternal)
            File(project.root, "src").walkTopDown().first { it.name.startsWith("main.") }.writeText(PROGRAM)
            assertContains(run(backend.consoleCommand(project, build(project))), "hello from nativeforge")
            runBlocking { container.projectRepository.forget(project) }
        } finally {
            parent.deleteRecursively()
        }
    }

    /** Exported apps are signed by code that runs here, then installed and opened as a user would. */
    @Test
    fun exportedAppsInstallAndStart() {
        for (template in listOf("console", "gles-cube")) {
            val packageId = "io.nativeforge.exported.${template.replace('-', '_')}"
            val project = project("export-$template", template, BuildSystemKind.SINGLE, null)
            val apk = export(project, ExportSettings(appName = "Exported", packageId = packageId))
            // The installer reads from the shell's folder, and Android 11's shell cannot read Android/data.
            @Suppress("DEPRECATION")
            val shared = File(context.externalMediaDirs.first(), "exported.apk")
            apk.copyTo(shared, overwrite = true)
            shell("cp ${shared.path} $SHELL_APK")
            assertContains(shell("pm install -r $SHELL_APK"), "Success", message = template)
            try {
                shell("logcat -c")
                shell("monkey -p $packageId -c android.intent.category.LAUNCHER 1")
                assertTrue(waitFor(20_000) { packageId in shell("ps -A") }, "$template started")
                Thread.sleep(5_000)
                val crashes = shell("logcat -d -s AndroidRuntime:E DEBUG:F libc:F")
                assertTrue(packageId !in crashes, "$template crashed:\n$crashes")
                assertContains(shell("ps -A"), packageId, message = "$template is still running")
            } finally {
                shell("pm uninstall $packageId")
                shell("rm $SHELL_APK")
            }
        }
    }

    @Test
    fun anAppBundleIsExported() {
        val settings = ExportSettings(appName = "Bundle", packageId = "io.nativeforge.exported.bundle", format = ExportSettings.Format.AAB)
        val bundle = export(project("export-bundle", "gles-cube", BuildSystemKind.SINGLE, null), settings)
        // Reading an entry to its end makes JarFile check the signature.
        JarFile(bundle).use { jar ->
            val dex = assertNotNull(jar.getJarEntry("base/dex/classes.dex"))
            jar.getInputStream(dex).use { it.copyTo(ByteArrayOutputStream()) }
            assertTrue(dex.certificates.orEmpty().isNotEmpty(), "the bundle is signed")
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

    private fun export(project: Project, settings: ExportSettings): File = runBlocking {
        val input = ExportAppUseCase.Input(
            project = project,
            settings = settings,
            signingKey = container.signingKeyStore.loadOrCreate(),
            abi = container.abi,
            templateApk = container::runtimeTemplateApk,
            bundleSkeleton = container::runtimeBundleSkeleton,
            outputDirectory = container.exportsDirectory,
        )
        val last = container.exportApp.export(input).toList().last()
        assertIs<AppExportEvent.Done>(last, "${project.name}: $last").file
    }

    /** Runs a command as `adb shell` does, without a shell's syntax. */
    private fun shell(command: String): String {
        val output = InstrumentationRegistry.getInstrumentation().uiAutomation.executeShellCommand(command)
        return ParcelFileDescriptor.AutoCloseInputStream(output).bufferedReader().use { it.readText() }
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
        const val SHELL_APK = "/data/local/tmp/nativeforge-exported.apk"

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
