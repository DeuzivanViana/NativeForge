package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.MesonBuildSystem
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.toolchain.Toolchain
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import org.junit.Assume.assumeTrue
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue

/**
 * Builds real Meson projects with the build machine's clang, Ninja and Python, as the phone
 * does with Termux's. Runs only when NATIVEFORGE_MESON_PY points at Meson's `meson.py` (and
 * NATIVEFORGE_CYTHON_PY at Cython's `cython.py` for the Cython case), for example the trees
 * `packages/build-android-libs.sh` stages for the meson and cython packages.
 */
class MesonHostBuildTest {

    private val meson = System.getenv("NATIVEFORGE_MESON_PY")?.let(::File)
    private val root: File = Files.createTempDirectory("nf-meson-host").toFile()

    /** The build machine's tools, found on PATH. */
    private class HostToolchain(private val bin: File) : Toolchain {
        override val abi = Abi.X86_64
        override val apiLevel = 24
        override val cCompiler = File(bin, "clang")
        override val cxxCompiler = File(bin, "clang++")
        override val cmake = File(bin, "cmake")
        override val ninja = File(bin, "ninja")
        override val make = File(bin, "make")
        override val python = File(bin, "python3")
        override val shell = File("/bin/sh")
        override val parallelJobs = 2
        // CLICOLOR_FORCE as ClangToolchain sets it for tools on the phone.
        override fun environment() = mapOf("PATH" to System.getenv("PATH").orEmpty(), "TERM" to "xterm-256color", "CLICOLOR_FORCE" to "0")
        override fun baseCompileFlags() = emptyList<String>()
        override fun baseLinkFlags() = emptyList<String>()
        override fun runtimeLibraries() = emptyList<File>()
        override fun missingComponents() = emptyList<String>()
    }

    private val toolchain = HostToolchain(File("/usr/bin"))

    private fun build(project: Project, vararg deps: NativeDependency): BuildEvent.Finished =
        assertIs<BuildEvent.Finished>(buildEvents(project, *deps).last())

    private fun buildEvents(project: Project, vararg deps: NativeDependency): List<BuildEvent> = runBlocking {
        val request = BuildRequest(project, toolchain, dependencies = listOf(NativeDependency("meson", tools = mapOf("meson" to meson!!))) + deps)
        val events = BuildExecutor(JvmProcessRunner()).execute(MesonBuildSystem().plan(request)).toList()
        val output = events.filterIsInstance<BuildEvent.Output>().joinToString("\n") { it.line }
        val finished = assertIs<BuildEvent.Finished>(events.last())
        assertTrue(finished.result.success, output)
        events
    }

    private fun run(program: File): String =
        ProcessBuilder(program.path).redirectErrorStream(true).start().let { it.inputStream.bufferedReader().readText().also { _ -> it.waitFor() } }

    @Test
    fun `a C project with a static package library builds, runs and is not set up twice`() {
        assumeTrue(meson?.isFile == true)
        // A "package": a static library NativeForge links into every program, by path.
        val pkg = File(root, "pkg").apply { File(this, "include").mkdirs(); File(this, "lib").mkdirs() }
        File(pkg, "include/greet.h").writeText("const char *greet(void);\n")
        File(pkg, "greet.c").writeText("const char *greet(void) { return \"hello from a package\"; }\n")
        ProcessBuilder("clang", "-c", "-fPIC", File(pkg, "greet.c").path, "-o", File(pkg, "greet.o").path).inheritIO().start().waitFor()
        ProcessBuilder("ar", "rcs", File(pkg, "lib/libgreet.a").path, File(pkg, "greet.o").path).inheritIO().start().waitFor()
        val dep = NativeDependency("greet", includeDirectories = listOf(File(pkg, "include")), libraryDirectories = listOf(File(pkg, "lib")), linkLibraries = listOf("greet"))

        val dir = File(root, "hello").apply { File(this, "src").mkdirs() }
        File(dir, "src/main.c").writeText("#include <stdio.h>\n#include <greet.h>\nint main(void) { puts(greet()); return 0; }\n")
        File(dir, "meson.build").writeText(
            "project('hello', 'c')\n" +
                "assert(meson.get_external_property('nativeforge', false))\n" +
                "executable('hello', 'src/main.c')\n",
        )
        val project = Project(dir, ProjectConfig(name = "hello", language = Language.C, buildSystem = BuildSystemKind.MESON))
        val first = build(project, dep)
        assertEquals("hello from a package", run(first.result.artifact!!.file).trim())

        val second = MesonBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(NativeDependency("meson", tools = mapOf("meson" to meson!!)), dep)))
        assertEquals(1, second.steps.size, "the second build only runs ninja")
    }

    @Test
    fun `the output keeps meson's and the compiler's colors`() {
        assumeTrue(meson?.isFile == true)
        val dir = File(root, "colors").apply { mkdirs() }
        File(dir, "main.c").writeText("int main(void) { int unused; return 0; }\n")
        File(dir, "meson.build").writeText("project('colors', 'c', default_options: ['warning_level=2'])\nexecutable('colors', 'main.c')\n")
        val project = Project(dir, ProjectConfig(name = "colors", language = Language.C, buildSystem = BuildSystemKind.MESON))
        val output = buildEvents(project).filterIsInstance<BuildEvent.Output>()
        fun styled(text: String) = output.first { text in it.line }.styled
        assertTrue('\u001b' in styled("The Meson build system"), "Meson's own messages")
        assertTrue('\u001b' in styled("unused variable"), "the compiler's warning")
    }

    @Test
    fun `a cython program embeds python`() {
        val cython = System.getenv("NATIVEFORGE_CYTHON_PY")?.let(::File)
        assumeTrue(meson?.isFile == true && cython?.isFile == true)
        val dir = File(root, "cy").apply { mkdirs() }
        File(dir, "main.pyx").writeText("# cython: language_level=3\ncdef int square(int x):\n    return x * x\nprint('cython', square(7))\n")
        File(dir, "meson.build").writeText(
            "project('cy', 'c', 'cython')\n" +
                "py = import('python').find_installation(pure: false)\n" +
                "executable('cy', 'main.pyx', dependencies: py.dependency(embed: true), cython_args: ['--embed'])\n",
        )
        val project = Project(dir, ProjectConfig(name = "cy", language = Language.C, buildSystem = BuildSystemKind.MESON))
        val finished = build(project, NativeDependency("cython", tools = mapOf("cython" to cython!!)))
        assertTrue("cython 49" in run(finished.result.artifact!!.file))
    }
}
