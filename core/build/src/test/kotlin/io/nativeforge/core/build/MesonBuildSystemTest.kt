package io.nativeforge.core.build

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.ArtifactResolution
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.build.system.MesonBuildSystem
import io.nativeforge.core.build.system.MesonIntrospection
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.toolchain.NativeDependency
import java.io.File
import java.nio.file.Files
import org.junit.Assume.assumeTrue
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

class MesonBuildSystemTest {

    private val root: File = Files.createTempDirectory("nf-meson").toFile()
    private val toolchain = FakeToolchain(File(root, "toolchain"))
    private val mesonPy = File(root, "pkgs/meson/share/meson/meson.py").apply { parentFile.mkdirs(); writeText("# meson") }
    private val meson = NativeDependency("meson", tools = mapOf("meson" to mesonPy))

    init {
        toolchain.python.apply { parentFile.mkdirs(); writeText("") }
    }

    private fun project(
        config: ProjectConfig = ProjectConfig(name = "m", buildSystem = BuildSystemKind.MESON),
        mesonBuild: String = "project('m', 'c')\nexecutable('main', 'main.c')\n",
    ): Project {
        val dir = File(root, config.name)
        File(dir, "meson.build").apply { parentFile.mkdirs(); writeText(mesonBuild) }
        return Project(dir, config)
    }

    private fun nativeFileLine(project: Project, key: String): String =
        File(MesonBuildSystem.buildDirectory(project, BuildType.DEBUG), MesonBuildSystem.NATIVE_FILE)
            .readLines().single { it.startsWith("$key = ") }

    private fun plan(project: Project, vararg deps: NativeDependency, type: BuildType = BuildType.DEBUG, allTargets: Boolean = false): BuildPlan =
        MesonBuildSystem().plan(BuildRequest(project, toolchain, type, listOf(meson) + deps, allTargets))

    private fun setupCommand(plan: BuildPlan): List<String> {
        val command = plan.steps.first().process.command
        return command.subList(command.indexOf(toolchain.python.path), command.size)
    }

    /** What a successful `meson setup` leaves behind. */
    private fun configured(buildDir: File) {
        File(buildDir, "meson-private/coredata.dat").apply { parentFile.mkdirs(); writeText("") }
        File(buildDir, "build.ninja").writeText("")
    }

    /** What the setup step does on success: the pending stamp becomes the stamp. */
    private fun setupSucceeded(buildDir: File) {
        File(buildDir, MesonBuildSystem.PENDING_STAMP).renameTo(File(buildDir, MesonBuildSystem.SETUP_STAMP))
        configured(buildDir)
    }

    @Test
    fun `meson is registered`() {
        assertIs<MesonBuildSystem>(BuildSystemRegistry.default().get(BuildSystemKind.MESON))
    }

    @Test
    fun `first build sets up with the native file, then ninja builds`() {
        val project = project()
        val plan = plan(project)
        val buildDir = MesonBuildSystem.buildDirectory(project, BuildType.DEBUG)
        assertEquals("debug-meson", buildDir.name)

        val setup = setupCommand(plan)
        assertEquals(listOf(toolchain.python.path, "-c", MesonBuildSystem.COLOR_CONSOLE, mesonPy.path, "setup"), setup.take(5))
        assertTrue("--native-file" in setup && File(buildDir, MesonBuildSystem.NATIVE_FILE).path in setup, setup.toString())
        assertTrue("--buildtype=debug" in setup)
        assertEquals(listOf(buildDir.path, project.root.path), setup.takeLast(2))
        assertFalse("--reconfigure" in setup)

        val build = plan.steps[1].process.command
        assertEquals(listOf(toolchain.ninja.path, "-C", buildDir.path, "-j", "4"), build)
        assertEquals(buildDir, plan.artifactSearchRoot)
        assertTrue(plan.resolveArtifact != null)
        assertEquals(toolchain.ninja.path, plan.steps[0].process.environment["NINJA"])
    }

    @Test
    fun `meson runs its test programs with the environment for built programs`() {
        // Meson builds and runs a program with the native file's flags before anything else. For
        // a full-screen project it loads Android's graphics libraries, which need the system's
        // liblzma.so and not Termux's copy in the prefix (see LibraryConflicts).
        val toolchain = FakeToolchain(File(root, "toolchain"), programEnvironment = mapOf("LD_PRELOAD" to "/system/lib64/liblzma.so"))
        val project = project(ProjectConfig(name = "na", buildSystem = BuildSystemKind.MESON, runtime = RuntimeKind.NATIVE_ACTIVITY))
        val plan = MesonBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(meson)))
        assertEquals(2, plan.steps.size)
        plan.steps.forEach { step ->
            assertEquals("/system/lib64/liblzma.so", step.process.environment["LD_PRELOAD"], step.description)
            assertEquals(toolchain.environment()["PATH"], step.process.environment["PATH"])
        }
    }

    @Test
    fun `ninja keeps the colors meson asks the compiler for`() {
        // Meson builds with -fdiagnostics-color=always (b_colorout), but Ninja strips colors from
        // a compiler's output unless CLICOLOR_FORCE is set, and the toolchain turns it off for tools.
        val toolchain = FakeToolchain(File(root, "toolchain"), programEnvironment = mapOf("CLICOLOR_FORCE" to "0"))
        val plan = MesonBuildSystem().plan(BuildRequest(project(), toolchain, dependencies = listOf(meson)))
        assertEquals(2, plan.steps.size)
        plan.steps.forEach { assertEquals("1", it.process.environment["CLICOLOR_FORCE"], it.description) }
    }

    @Test
    fun `meson setup colors its own messages as it does on a terminal`() {
        val python = listOf("/usr/bin/python3", "/bin/python3").map(::File).firstOrNull { it.canExecute() }
        assumeTrue(python != null)
        // Stands in for meson.py: reports what Meson's console logger reads to decide on colors.
        mesonPy.writeText(
            "import sys\n" +
                "print(__name__, getattr(sys.stdout, 'colorize_console', None), sys.argv[0], ' '.join(sys.argv[1:3]), sys.path[0])\n",
        )
        val project = project()
        // Setup runs in the project folder; Python files there must not replace the ones Meson imports.
        File(project.root, "runpy.py").writeText("raise SystemExit('the project folder was on the import path')\n")
        val command = setupCommand(plan(project)).toMutableList()
        command[0] = python!!.path
        val process = ProcessBuilder(command).directory(project.root).redirectErrorStream(true).start()
        val output = process.inputStream.bufferedReader().readText().trim()
        assertEquals(0, process.waitFor(), output)
        // As `python3 meson.py`: Meson's own folder first on the import path.
        assertEquals("__main__ True ${mesonPy.path} setup --native-file ${mesonPy.parent}", output)
    }

    @Test
    fun `the native file carries the compiler, flags and package libraries`() {
        val lib = File(root, "pkgs/sdl3/lib").apply { mkdirs() }
        File(lib, "libbox2d.a").writeText("")
        val sdl = NativeDependency(
            "sdl3", includeDirectories = listOf(File(root, "pkgs/sdl3/include")), libraryDirectories = listOf(lib),
            linkLibraries = listOf("box2d"),
        )
        val project = project(ProjectConfig(name = "g", buildSystem = BuildSystemKind.MESON, runtime = RuntimeKind.SDL3))
        plan(project, sdl, type = BuildType.RELEASE)
        val ini = File(MesonBuildSystem.buildDirectory(project, BuildType.RELEASE), MesonBuildSystem.NATIVE_FILE).readText()
        assertTrue("c = '${toolchain.cCompiler.path}'" in ini, ini)
        assertTrue("cpp = '${toolchain.cxxCompiler.path}'" in ini, ini)
        assertTrue("pkg-config = '${toolchain.pkgConfig.path}'" in ini, ini)
        assertTrue("nativeforge = true" in ini, ini)
        assertTrue("'-isystem', '${File(root, "pkgs/sdl3/include").path}'" in ini, ini)
        assertTrue("'-fPIC'" in ini, ini)
        assertTrue("'${File(lib, "libbox2d.a").path}'" in ini, "package libraries are linked by path: $ini")
        assertFalse("'-shared'" in ini, "shared_library() adds -shared itself: $ini")
        assertTrue("cython" !in ini, "no cython without the package: $ini")
    }

    @Test
    fun `the entry point goes to the target that asks for it, not to meson's compiler checks`() {
        // Meson links a test program with c_link_args before anything else. Forcing the
        // entry point there pulls android_native_app_glue in, whose android_main the test
        // program lacks, and Meson reports that the compiler cannot compile programs.
        val mesonBuild = """
            project('na', 'c')
            entry = meson.get_external_property('${MesonBuildSystem.ENTRY_LINK_ARGS_PROPERTY}', [])
            shared_library('main', 'main.c', link_args: entry)
        """.trimIndent()
        val project = project(ProjectConfig(name = "na", buildSystem = BuildSystemKind.MESON, runtime = RuntimeKind.NATIVE_ACTIVITY), mesonBuild)
        plan(project)
        assertFalse("ANativeActivity_onCreate" in nativeFileLine(project, "c_link_args"))
        assertFalse("ANativeActivity_onCreate" in nativeFileLine(project, "cpp_link_args"))
        assertEquals(
            "${MesonBuildSystem.ENTRY_LINK_ARGS_PROPERTY} = ['-Wl,-u,ANativeActivity_onCreate']",
            nativeFileLine(project, MesonBuildSystem.ENTRY_LINK_ARGS_PROPERTY),
        )
    }

    @Test
    fun `a meson build that does not ask for the entry point still gets it from the link arguments`() {
        val project = project(ProjectConfig(name = "old", buildSystem = BuildSystemKind.MESON, runtime = RuntimeKind.NATIVE_ACTIVITY))
        plan(project)
        assertTrue("'-Wl,-u,ANativeActivity_onCreate'" in nativeFileLine(project, "c_link_args"))
        assertEquals("${MesonBuildSystem.ENTRY_LINK_ARGS_PROPERTY} = []", nativeFileLine(project, MesonBuildSystem.ENTRY_LINK_ARGS_PROPERTY))
    }

    @Test
    fun `cython from its package runs with the toolchain's python`() {
        val cythonPy = File(root, "pkgs/cython/share/cython/cython.py").apply { parentFile.mkdirs(); writeText("") }
        val project = project()
        plan(project, NativeDependency("cython", tools = mapOf("cython" to cythonPy)))
        val ini = File(MesonBuildSystem.buildDirectory(project, BuildType.DEBUG), MesonBuildSystem.NATIVE_FILE).readText()
        assertTrue("cython = ['${toolchain.python.path}', '${cythonPy.path}']" in ini, ini)
    }

    @Test
    fun `ccache wraps the compilers when it is used`() {
        val ccache = File(root, "toolchain/bin/ccache")
        val cached = FakeToolchain(File(root, "toolchain"), compilerCache = ccache)
        val project = project()
        MesonBuildSystem().plan(BuildRequest(project, cached, dependencies = listOf(meson)))
        val ini = File(MesonBuildSystem.buildDirectory(project, BuildType.DEBUG), MesonBuildSystem.NATIVE_FILE).readText()
        assertTrue("c = ['${ccache.path}', '${cached.cCompiler.path}']" in ini, ini)
    }

    @Test
    fun `setup runs again only when its arguments or the native file change`() {
        val project = project()
        val buildDir = MesonBuildSystem.buildDirectory(project, BuildType.DEBUG)
        assertEquals(2, plan(project).steps.size)
        setupSucceeded(buildDir)

        // Nothing changed: ninja alone (it re-runs Meson itself when meson.build changes).
        assertEquals(1, plan(project).steps.size)

        // New options: reconfigure the existing folder.
        val withOption = project.copy(config = project.config.copy(mesonOptions = mapOf("warning_level" to "3")))
        val again = plan(withOption)
        assertEquals(2, again.steps.size)
        val setup = setupCommand(again)
        assertTrue("--reconfigure" in setup && "-Dwarning_level=3" in setup, setup.toString())
    }

    @Test
    fun `a failed setup runs again on the next build`() {
        val project = project()
        val buildDir = MesonBuildSystem.buildDirectory(project, BuildType.DEBUG)
        plan(project)
        // The setup step failed: its pending stamp was never moved into place.
        assertEquals(2, plan(project).steps.size)
        // A folder whose setup succeeded once but was later wiped is set up again too.
        setupSucceeded(buildDir)
        File(buildDir, "meson-private/coredata.dat").delete()
        assertEquals(2, plan(project).steps.size)
    }

    @Test
    fun `the setup step records its stamp only when meson succeeds`() {
        val project = project()
        val step = plan(project).steps.first().process.command
        assertEquals(toolchain.shell.path, step.first())
        val script = step[2]
        assertTrue("\"$@\" && mv -f" in script, script)
    }

    @Test
    fun `the build target and arguments go to ninja`() {
        val project = project(ProjectConfig(name = "t", buildSystem = BuildSystemKind.MESON, buildTarget = "app", buildArguments = listOf("-v")))
        assertEquals(listOf("-v", "app"), plan(project).steps.last().process.command.takeLast(2))
        assertFalse("app" in plan(project, allTargets = true).steps.last().process.command)
        assertFalse(plan(project, allTargets = true).requiresArtifact)
    }

    @Test
    fun `meson needs its package and python`() {
        val project = project()
        val missing = assertFailsWith<IllegalArgumentException> { MesonBuildSystem().plan(BuildRequest(project, toolchain)) }
        assertTrue("Meson" in missing.message!!, missing.message)
        toolchain.python.delete()
        val noPython = assertFailsWith<IllegalArgumentException> { plan(project) }
        assertTrue("python" in noPython.message!!, noPython.message)
    }

    @Test
    fun `the program comes from meson's introspection`() {
        val project = project(ProjectConfig(name = "intro", buildSystem = BuildSystemKind.MESON, runTarget = "tool"))
        val buildDir = MesonBuildSystem.buildDirectory(project, BuildType.DEBUG)
        val plan = plan(project)
        File(buildDir, "meson-info").mkdirs()
        File(buildDir, "meson-info/intro-targets.json").writeText(
            """[{"name":"tool","type":"executable","filename":["${File(buildDir, "sub/tool").path}"]},
               {"name":"tool_tests","type":"executable","filename":["${File(buildDir, "tool_tests").path}"]},
               {"name":"util","type":"static library","filename":["${File(buildDir, "libutil.a").path}"]}]""",
        )
        val found = assertIs<ArtifactResolution.Found>(plan.resolveArtifact!!.invoke())
        assertEquals(File(buildDir, "sub/tool"), found.file)
    }

    @Test
    fun `introspection lists programs and marks the ones tests run`() {
        val buildDir = File(root, "introspect").apply { mkdirs() }
        assertNull(MesonIntrospection.programs(buildDir))
        File(buildDir, "meson-info").mkdirs()
        File(buildDir, "meson-info/intro-targets.json").writeText(
            """[{"name":"app","type":"executable","filename":["${File(buildDir, "app").path}"]},
               {"name":"checks","type":"executable","filename":["${File(buildDir, "checks").path}"]},
               {"name":"plugin","type":"shared module","filename":["${File(buildDir, "plugin.so").path}"]},
               {"name":"core","type":"shared library","filename":["${File(buildDir, "libcore.so").path}"]},
               {"name":"gen","type":"custom","filename":["${File(buildDir, "gen.h").path}"]}]""",
        )
        File(buildDir, "meson-info/intro-tests.json").writeText("""[{"name":"unit","cmd":["${File(buildDir, "checks").path}","--fast"]}]""")
        val programs = MesonIntrospection.programs(buildDir)!!
        assertEquals(listOf("app", "checks", "plugin", "core"), programs.map { it.name })
        assertEquals(listOf(false, true, false, false), programs.map { it.isTest })
        assertEquals(ArtifactKind.SHARED_LIBRARY, programs.first { it.name == "plugin" }.kind)
    }

    @Test
    fun `meson test runs the tests of the build folder`() {
        val buildDir = File(root, "b")
        assertEquals(
            listOf(toolchain.python.path, mesonPy.path, "test", "-C", buildDir.path, "--print-errorlogs", "--num-processes", "4"),
            MesonBuildSystem.testCommand(toolchain, mesonPy, buildDir),
        )
    }

    @Test
    fun `native file strings are escaped`() {
        assertEquals("'a\\'b\\\\c'", MesonBuildSystem.quote("a'b\\c"))
        assertEquals("'-DX\\n[binaries]'", MesonBuildSystem.quote("-DX\n[binaries]"))
    }
}
