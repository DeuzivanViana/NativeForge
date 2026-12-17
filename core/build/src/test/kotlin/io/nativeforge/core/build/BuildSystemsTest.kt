package io.nativeforge.core.build

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.CMakeBuildSystem
import io.nativeforge.core.build.system.CompilerFlags
import io.nativeforge.core.build.system.MakeBuildSystem
import io.nativeforge.core.build.system.NinjaBuildSystem
import io.nativeforge.core.project.model.CMakeGenerator
import io.nativeforge.core.build.system.IncrementalChecker
import io.nativeforge.core.build.system.SingleSourceBuildSystem
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.toolchain.NativeDependency
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class BuildSystemsTest {

    private val root: File = Files.createTempDirectory("nf-build").toFile()
    private val toolchain = FakeToolchain(File(root, "toolchain"))

    private fun project(config: ProjectConfig, vararg files: Pair<String, String>): Project {
        val dir = File(root, config.name)
        files.forEach { (path, content) -> File(dir, path).apply { parentFile.mkdirs(); writeText(content) } }
        return Project(dir, config)
    }

    @Test
    fun `single source console project compiles each file then links`() {
        val project = project(
            ProjectConfig(name = "hello", language = Language.CPP),
            "src/main.cpp" to "int main(){}",
            "src/util.c" to "int f(){return 1;}",
        )
        val plan = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain))

        assertEquals(3, plan.steps.size)
        val util = plan.steps.first { it.description.contains("util.c") }.process.command
        assertEquals(toolchain.cCompiler.path, util.first())
        assertTrue("-std=c17" in util, "C files use a C standard even in C++ projects")

        val link = plan.steps.last().process.command
        assertEquals(toolchain.cxxCompiler.path, link.first())
        assertEquals(ArtifactKind.EXECUTABLE, plan.artifact.kind)
        assertEquals("hello", plan.artifact.file.name)
    }

    @Test
    fun `library sources are compiled in their own folder and linked with the program`() {
        val project = project(ProjectConfig(name = "tui", language = Language.C), "src/main.c" to "int main(){}")
        val shim = File(root, "web-curses/src/nfcurses.c").apply { parentFile.mkdirs(); writeText("int initscr;") }
        val dep = NativeDependency("curses (web)", includeDirectories = listOf(File(root, "web-curses/include")), sources = listOf(shim))
        val plan = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(dep)))

        val compile = plan.steps.first { it.description.contains("nfcurses.c") }
        assertEquals("Compiling deps/curses__web_/nfcurses.c", compile.description)
        assertTrue(shim.path in compile.process.command)
        val obj = compile.process.command[compile.process.command.indexOf("-o") + 1]
        assertTrue(obj.endsWith("obj/deps/curses__web_/nfcurses.c.o"), obj)
        assertTrue(obj in plan.steps.last().process.command, "the library object is linked")
    }

    @Test
    fun `graphical runtime produces a position independent shared library`() {
        val sdlRoot = File(root, "sdl2")
        val project = project(
            ProjectConfig(name = "game", runtime = RuntimeKind.SDL2),
            "src/main.cpp" to "int main(){}",
        )
        val dependency = NativeDependency(
            name = "sdl2",
            includeDirectories = listOf(File(sdlRoot, "include/SDL2")),
            libraryDirectories = listOf(File(sdlRoot, "lib")),
            linkLibraries = listOf("SDL2"),
            runtimeLibraries = listOf(File(sdlRoot, "lib/libSDL2.so")),
        )
        val plan = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(dependency)))

        val compile = plan.steps.first().process.command
        assertTrue("-fPIC" in compile)
        val system = compile.indexOf("${sdlRoot.path}/include/SDL2")
        assertTrue(system > 0 && compile[system - 1] == "-isystem", "library headers are system headers")
        val link = plan.steps.last().process.command
        assertTrue("-shared" in link && "-lSDL2" in link)
        // Missing symbols must fail the link, not the program's start-up.
        assertTrue("-Wl,--no-undefined" in link)
        assertTrue("-lm" in link)
        assertEquals("libmain.so", plan.artifact.file.name)
        assertEquals(listOf(File(sdlRoot, "lib/libSDL2.so")), plan.artifact.runtimeLibraries)
    }

    /** A package folder like the bundled ones: static archives and shared libraries with a soname. */
    private fun packageLib(dir: String, vararg files: String): File = File(root, dir).apply {
        mkdirs()
        files.forEach { name ->
            File(this, name).writeBytes(if (name.endsWith(".so")) TestElf.build(soname = name) else "!<arch>\n".toByteArray())
        }
    }

    @Test
    fun `package libraries are linked by path, not searched for`() {
        // The toolchain folder (first on clang's search path, from clang.cfg) has Termux's
        // libformw.so.6; the package ships libformw.a. -lformw would pick Termux's copy.
        val ncurses = packageLib("ncursesw/lib", "libformw.a", "libncursesw.a")
        val sdl = packageLib("sdl2/lib", "libSDL2.so", "libSDL2main.a")
        val project = project(
            ProjectConfig(name = "tui2", language = Language.C, linkerFlags = listOf("-lSDL2main", "-lfoo", "-l:libbar.a")),
            "src/main.c" to "int main(){}",
        )
        val deps = listOf(
            NativeDependency("sdl2", libraryDirectories = listOf(sdl), linkLibraries = listOf("SDL2")),
            NativeDependency("ncursesw", libraryDirectories = listOf(ncurses), linkLibraries = listOf("formw", "ncursesw", "log"), linkFlags = listOf("-lformw")),
        )
        val link = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain, dependencies = deps)).steps.last().process.command

        val expected = listOf(
            File(ncurses, "libformw.a").path, File(ncurses, "libncursesw.a").path, "-llog", File(ncurses, "libformw.a").path,
            File(sdl, "libSDL2.so").path,
            File(sdl, "libSDL2main.a").path, "-lfoo", "-l:libbar.a",
            "-lm",
        )
        assertEquals(expected, link.takeLast(expected.size))
        assertTrue("-lformw" !in link && "-lSDL2" !in link, link.joinToString(" "))
        // The folders stay for the rpath (programs run from the IDE) and other -l flags.
        assertTrue("-L${ncurses.path}" in link && "-Wl,-rpath,${sdl.path}" in link)
    }

    @Test
    fun `a shared library without a soname is left to the linker`() {
        // Linked by path, it would be recorded by that path in the program.
        val dir = File(root, "nosoname/lib").apply { mkdirs() }
        File(dir, "libfoo.so").writeBytes(TestElf.build())
        val project = project(ProjectConfig(name = "ns", language = Language.C), "src/main.c" to "int main(){}")
        val dep = NativeDependency("foo", libraryDirectories = listOf(dir), linkLibraries = listOf("foo"))
        val link = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(dep))).steps.last().process.command
        assertTrue("-lfoo" in link)
    }

    @Test
    fun `cmake and makefile builds get the same package library paths`() {
        val ncurses = packageLib("ncw/lib", "libformw.a", "libncursesw.a")
        val dep = NativeDependency("ncursesw", libraryDirectories = listOf(ncurses), linkLibraries = listOf("formw", "ncursesw", "m"))

        val cmakeProject = project(ProjectConfig(name = "cmn", buildSystem = BuildSystemKind.CMAKE), "CMakeLists.txt" to "project(cmn)")
        val cache = cmakeCache(CMakeBuildSystem().plan(BuildRequest(cmakeProject, toolchain, dependencies = listOf(dep))))
        assertEquals("${File(ncurses, "libformw.a").path};${File(ncurses, "libncursesw.a").path};m", cache["NATIVEFORGE_LIBRARIES"])
        assertTrue(File(ncurses, "libformw.a").path in cache.getValue("CMAKE_C_STANDARD_LIBRARIES"))

        // A desktop Makefile's own -lncursesw goes through the cc wrapper, which swaps in the path.
        File(toolchain.make.path).apply { parentFile.mkdirs(); writeText("") }
        val makeProject = project(ProjectConfig(name = "mkn", buildSystem = BuildSystemKind.MAKE), "Makefile" to "all:\n")
        MakeBuildSystem().plan(BuildRequest(makeProject, toolchain, dependencies = listOf(dep)))
        val cc = File(makeProject.root, "build/.nativeforge/bin/cc").readText()
        assertTrue("-lncursesw) a=${File(ncurses, "libncursesw.a").path} ;;" in cc, cc)
    }

    @Test
    fun `console programs are not linked with the shared library guards`() {
        val project = project(ProjectConfig(name = "cli", language = Language.C), "src/main.c" to "int main(){}")
        val link = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain)).steps.last().process.command
        assertTrue("-Wl,--no-undefined" !in link && "-shared" !in link)
        assertTrue("-lm" in link)
    }

    @Test
    fun `unchanged sources are not recompiled`() {
        val project = project(ProjectConfig(name = "inc", language = Language.C), "src/main.c" to "int main(){}")
        val system = SingleSourceBuildSystem()
        val first = system.plan(BuildRequest(project, toolchain))
        assertEquals(2, first.steps.size)

        // Simulate clang producing outputs and a depfile.
        val objectFile = File(project.buildDirectory, "debug/obj/main.c.o").apply { writeText("obj") }
        File(project.buildDirectory, "debug/obj/main.c.d").writeText("${objectFile.path}: ${project.root}/src/main.c\n")
        first.artifact.file.writeText("elf")
        val past = System.currentTimeMillis() - 10_000
        File(project.root, "src/main.c").setLastModified(past)
        objectFile.setLastModified(past + 1000)

        assertEquals(0, system.plan(BuildRequest(project, toolchain)).steps.size)
    }

    @Test
    fun `depfile parsing handles continuations and escaped spaces`() {
        val deps = IncrementalChecker.parseDepFile("out.o: src/a.c \\\n  include/my\\ header.h /usr/b.h\n")
        assertEquals(listOf("src/a.c", "include/my header.h", "/usr/b.h"), deps)
    }

    @Test
    fun `cmake plan configures with ninja and passes package prefixes`() {
        val project = project(
            ProjectConfig(name = "cm", buildSystem = BuildSystemKind.CMAKE, runtime = RuntimeKind.NATIVE_ACTIVITY),
            "CMakeLists.txt" to "project(cm)",
        )
        val prefix = File(root, "raylib")
        val plan = CMakeBuildSystem().plan(
            BuildRequest(project, toolchain, dependencies = listOf(NativeDependency("raylib", cmakePrefixes = listOf(prefix)))),
        )
        val configure = plan.steps[0].process.command
        assertTrue(configure.containsAll(listOf("-G", "Ninja")))
        val cache = cmakeCache(plan)
        assertEquals(prefix.path, cache["CMAKE_PREFIX_PATH"])
        assertEquals("NATIVE_ACTIVITY", cache["NATIVEFORGE_RUNTIME"])
        // Projects that ignore the NATIVEFORGE_* variables must not get an "unused variables" warning:
        // they come from an initial-cache script, not -D, and no deprecated flag is needed.
        assertTrue(configure.none { it.startsWith("-D") || it == "--no-warn-unused-cli" }, configure.toString())
        assertEquals(listOf(toolchain.cmake.path, "--build"), plan.steps[1].process.command.take(2))
        assertEquals("libmain.so", plan.artifact.file.name)
    }

    @Test
    fun `cmake links package libraries into every target without editing CMakeLists`() {
        val project = project(
            ProjectConfig(name = "cm2", buildSystem = BuildSystemKind.CMAKE, runtime = RuntimeKind.NATIVE_ACTIVITY),
            "CMakeLists.txt" to "project(cm2)",
        )
        val dep = NativeDependency("raylib", includeDirectories = listOf(File(root, "rl/include")),
            libraryDirectories = listOf(File(root, "rl/lib")), linkLibraries = listOf("raylib", "EGL"))
        val cache = cmakeCache(CMakeBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(dep))))
        assertTrue("-isystem ${File(root, "rl/include").path}" in cache.getValue("CMAKE_CXX_FLAGS"))
        assertTrue(cache.getValue("CMAKE_CXX_STANDARD_LIBRARIES").contains("-lraylib -lEGL"))
        assertTrue(cache.getValue("CMAKE_SHARED_LINKER_FLAGS").contains("--no-undefined"))
        assertEquals("raylib;EGL", cache["NATIVEFORGE_LIBRARIES"])
    }

    @Test
    fun `cmake can use the makefile generator in its own build folder`() {
        File(toolchain.make.path).apply { parentFile.mkdirs(); writeText("") }
        val project = project(
            ProjectConfig(name = "cm3", buildSystem = BuildSystemKind.CMAKE, cmakeGenerator = CMakeGenerator.MAKEFILES),
            "CMakeLists.txt" to "project(cm3)",
        )
        val plan = CMakeBuildSystem().plan(BuildRequest(project, toolchain))
        val configure = plan.steps[0].process.command
        assertTrue(configure.containsAll(listOf("-G", "Unix Makefiles")))
        assertEquals(toolchain.make.path, cmakeCache(plan)["CMAKE_MAKE_PROGRAM"])
        assertTrue(plan.steps[1].process.command.containsAll(listOf("--", "SHELL=/system/bin/sh")))
        assertEquals("debug-makefiles", plan.artifact.file.parentFile.name)
    }

    @Test
    fun `make runs the project makefile with compiler variables`() {
        File(toolchain.make.path).apply { parentFile.mkdirs(); writeText("") }
        val project = project(
            ProjectConfig(name = "mk", buildSystem = BuildSystemKind.MAKE, buildTarget = "game", artifactPath = "bin/game"),
            "Makefile" to "all:\n",
        )
        val dep = NativeDependency("lua", libraryDirectories = listOf(File(root, "lua/lib")), linkLibraries = listOf("lua"))
        val plan = MakeBuildSystem().plan(BuildRequest(project, toolchain, dependencies = listOf(dep)))
        val step = plan.steps.single().process
        assertEquals(listOf(toolchain.make.path, "-C", project.root.path, "-j4", "SHELL=/system/bin/sh", "game"), step.command)
        // CC is the generated wrapper, first on PATH, which adds the target and the packages.
        val wrappers = File(project.root, "build/.nativeforge/bin")
        assertEquals(File(wrappers, "cc").path, step.environment.getValue("CC"))
        assertTrue(step.environment.getValue("PATH").startsWith(wrappers.path + ":"))
        val gxx = File(wrappers, "g++").readText()
        assertTrue(toolchain.cxxCompiler.path in gxx && "--target=aarch64-linux-android24" in gxx && "-llua" in gxx)
        assertTrue("-lX11" in gxx, "desktop-only libraries are dropped by the wrapper")
        assertTrue("-lua" !in step.environment.getValue("LDLIBS") && "-llua" in step.environment.getValue("LDLIBS"))
        assertTrue("-L${File(root, "lua/lib").path}" in step.environment.getValue("LDFLAGS"))
        assertEquals(File(project.root, "bin/game"), plan.artifact.file)
        assertEquals(project.root, plan.artifactSearchRoot)
    }

    @Test
    fun `ninja runs build ninja in the project folder`() {
        val project = project(ProjectConfig(name = "nj", buildSystem = BuildSystemKind.NINJA), "build.ninja" to "")
        val command = NinjaBuildSystem().plan(BuildRequest(project, toolchain)).steps.single().process.command
        assertEquals(listOf(toolchain.ninja.path, "-C", project.root.path, "-j", "4"), command)
    }

    @Test
    fun `sources in hidden and build folders are not compiled`() {
        val project = project(
            ProjectConfig(name = "rootsrc", sourceDir = "."),
            "main.c" to "int main(){}",
            "build/CMakeFiles/CompilerIdC/CMakeCCompilerId.c" to "",
            ".git/x.c" to "",
        )
        val plan = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain))
        assertEquals(2, plan.steps.size)
    }

    @Test
    fun `program files and source folders outside the project are rejected`() {
        val project = project(ProjectConfig(name = "esc", buildSystem = BuildSystemKind.NINJA, artifactPath = "../../etc/passwd"), "build.ninja" to "")
        kotlin.test.assertFailsWith<IllegalArgumentException> { NinjaBuildSystem().plan(BuildRequest(project, toolchain)) }
        val single = project(ProjectConfig(name = "esc2", sourceDir = "../esc"), "src/main.c" to "int main(){}")
        kotlin.test.assertFailsWith<IllegalArgumentException> { SingleSourceBuildSystem().plan(BuildRequest(single, toolchain)) }
    }

    @Test
    fun `a step that failed after a flag change is not taken for up to date`() {
        val project = project(ProjectConfig(name = "flags", language = Language.C), "src/main.c" to "int main(){}")
        val system = SingleSourceBuildSystem()
        val first = system.plan(BuildRequest(project, toolchain))
        val objectFile = File(project.buildDirectory, "debug/obj/main.c.o").apply { writeText("obj") }
        File(project.buildDirectory, "debug/obj/main.c.d").writeText("${objectFile.path}: ${project.root}/src/main.c\n")
        first.artifact.file.writeText("elf")
        val past = System.currentTimeMillis() - 10_000
        File(project.root, "src/main.c").setLastModified(past)
        objectFile.setLastModified(past + 1000)

        // A new flag: everything is planned again, and the old outputs are gone before the steps run.
        val changed = project.copy(config = project.config.copy(compilerFlags = listOf("-Werror")))
        val second = system.plan(BuildRequest(changed, toolchain))
        assertEquals(2, second.steps.size)
        assertTrue(!objectFile.exists() && !first.artifact.file.exists(), "old outputs would pass for up to date")

        // The compile failed (no output written): the next build tries again instead of linking old objects.
        assertEquals(2, system.plan(BuildRequest(changed, toolchain)).steps.size)
    }

    @Test
    fun `cmake without a target never names the build folder as the program`() {
        val project = project(
            ProjectConfig(name = "third", buildSystem = BuildSystemKind.CMAKE, cmakeTarget = ""),
            "CMakeLists.txt" to "project(third)",
        )
        val plan = CMakeBuildSystem().plan(BuildRequest(project, toolchain))
        assertEquals("third", plan.artifact.file.name)
        assertEquals(project.buildDirectory(io.nativeforge.core.project.model.BuildType.DEBUG), plan.artifactSearchRoot)
    }

    @Test
    fun `cmake also builds the program chosen to run`() {
        val project = project(
            ProjectConfig(name = "both", buildSystem = BuildSystemKind.CMAKE, cmakeTarget = "app", runTarget = "app_tests"),
            "CMakeLists.txt" to "project(both)",
        )
        val plan = CMakeBuildSystem().plan(BuildRequest(project, toolchain))
        val build = plan.steps[1].process.command
        assertEquals(listOf("--target", "app", "app_tests"), build.subList(build.indexOf("--target"), build.indexOf("--target") + 3))
        assertTrue(File(plan.artifactSearchRoot, ".cmake/api/v1/query/client-nativeforge/codemodel-v2").isFile)
        assertTrue(plan.resolveArtifact != null)
    }

    @Test
    fun `cmake with all targets builds everything and needs no program`() {
        val project = project(
            ProjectConfig(name = "alltests", buildSystem = BuildSystemKind.CMAKE, cmakeTarget = "app", runTarget = "app"),
            "CMakeLists.txt" to "project(alltests)",
        )
        val plan = CMakeBuildSystem().plan(BuildRequest(project, toolchain, allTargets = true))
        assertTrue("--target" !in plan.steps[1].process.command)
        assertFalse(plan.requiresArtifact)
    }

    @Test
    fun `an explicit program file wins over the cmake targets`() {
        val project = project(
            ProjectConfig(name = "explicit", buildSystem = BuildSystemKind.CMAKE, runTarget = "app", artifactPath = "out/prog"),
            "CMakeLists.txt" to "project(explicit)",
        )
        val plan = CMakeBuildSystem().plan(BuildRequest(project, toolchain))
        assertEquals(File(project.root, "out/prog"), plan.artifact.file)
        assertEquals(null, plan.resolveArtifact)
    }

    @Test
    fun `ctest runs the tests of the cmake build folder`() {
        val project = project(ProjectConfig(name = "ct", buildSystem = BuildSystemKind.CMAKE), "CMakeLists.txt" to "project(ct)")
        val buildDir = CMakeBuildSystem.buildDirectory(project, io.nativeforge.core.project.model.BuildType.DEBUG)
        assertEquals(project.buildDirectory(io.nativeforge.core.project.model.BuildType.DEBUG), buildDir)
        assertEquals(
            listOf(toolchain.ctest.path, "--test-dir", buildDir.path, "--output-on-failure", "--parallel", toolchain.parallelJobs.toString()),
            CMakeBuildSystem.testCommand(toolchain, buildDir),
        )
        val makefiles = project.copy(config = project.config.copy(cmakeGenerator = CMakeGenerator.MAKEFILES))
        assertEquals("debug-makefiles", CMakeBuildSystem.buildDirectory(makefiles, io.nativeforge.core.project.model.BuildType.DEBUG).name)
    }

    @Test
    fun `the built-in build asks clang for colored diagnostics, which the project can turn off`() {
        val project = project(
            ProjectConfig(name = "colors", language = Language.C, compilerFlags = listOf("-fdiagnostics-color=never")),
            "src/main.c" to "int main(){}",
        )
        val plan = SingleSourceBuildSystem().plan(BuildRequest(project, toolchain))
        val compile = plan.steps.first().process.command
        val link = plan.steps.last().process.command
        assertTrue(CompilerFlags.COLOR_DIAGNOSTICS in compile && CompilerFlags.COLOR_DIAGNOSTICS in link)
        // Clang takes the last of the two, so the project's own choice wins.
        assertTrue(compile.indexOf(CompilerFlags.COLOR_DIAGNOSTICS) < compile.indexOf("-fdiagnostics-color=never"))
    }

    @Test
    fun `cmake builds color their output the way cmake itself does`() {
        val project = project(
            ProjectConfig(name = "cmcolor", buildSystem = BuildSystemKind.CMAKE),
            "CMakeLists.txt" to "project(cmcolor)",
        )
        val plan = CMakeBuildSystem().plan(BuildRequest(project, toolchain))
        val cache = cmakeCache(plan)
        // CMake adds the compiler's color flag to the build only, not to try_compile checks,
        // whose results come from matching the compiler's plain output.
        assertEquals("ON", cache["CMAKE_COLOR_DIAGNOSTICS"])
        assertFalse("diagnostics-color" in cache.getValue("CMAKE_C_FLAGS"))
        // Ninja and CMake's Makefiles keep colors in a pipe only when forced.
        plan.steps.forEach { assertEquals("1", it.process.environment["CLICOLOR_FORCE"], it.description) }
    }

    @Test
    fun `makefiles and build ninja files get no forced colors`() {
        File(toolchain.make.path).apply { parentFile.mkdirs(); writeText("") }
        val project = project(ProjectConfig(name = "mkcolor", buildSystem = BuildSystemKind.MAKE), "Makefile" to "all:\n")
        val step = MakeBuildSystem().plan(BuildRequest(project, toolchain)).steps.single().process
        // Their own rules may read the compiler's output ($(shell $(CC) ...)), so it stays plain.
        assertFalse("diagnostics-color" in step.environment.getValue("CFLAGS"))
        assertFalse(step.environment["CLICOLOR_FORCE"] == "1")
        assertFalse("diagnostics-color" in File(project.root, "build/.nativeforge/bin/cc").readText())
    }
}
