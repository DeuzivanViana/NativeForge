package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.CMakeBuildSystem
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.project.CMakePresets
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.CMakeGenerator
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
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** CMake projects configured with a preset of their CMakePresets.json. */
class CMakePresetBuildTest {

    private val root: File = Files.createTempDirectory("nf-preset-build").toFile()
    private val fake = FakeToolchain(File(root, "toolchain"))

    @AfterTest
    fun cleanUp() {
        root.deleteRecursively()
    }

    private fun project(config: ProjectConfig = ProjectConfig(name = "app", buildSystem = BuildSystemKind.CMAKE, cmakeTarget = "", cmakePreset = "debug", cmakeReleasePreset = "release")): Project {
        val dir = File(root, "app")
        FILES.forEach { (path, text) -> File(dir, path).apply { parentFile.mkdirs(); writeText(text) } }
        return Project(dir, config)
    }

    private fun Project.with(change: ProjectConfig.() -> ProjectConfig) = copy(config = config.change())

    private fun plan(project: Project, type: BuildType = BuildType.DEBUG, allTargets: Boolean = false, toolchain: Toolchain = fake) =
        CMakeBuildSystem().plan(BuildRequest(project, toolchain, type, allTargets = allTargets))

    private val BuildPlan.configure get() = steps[0].process.command

    @Test
    fun `the preset is applied and configured in its own folder`() {
        val project = project()
        val plan = plan(project)
        assertTrue("--preset=debug" in plan.configure)
        val folder = File(project.root, "build/debug").path
        assertEquals(folder, plan.configure[plan.configure.indexOf("-B") + 1])
        assertEquals(folder, CMakeBuildSystem.buildDirectory(project, BuildType.DEBUG).path)
        assertEquals("1", plan.steps[0].process.environment["NATIVEFORGE"])
        val cache = cmakeCache(plan)
        assertEquals(fake.cxxCompiler.path, cache["CMAKE_CXX_COMPILER"])
        assertEquals("debug", cache["NATIVEFORGE_PRESET"])
        assertFalse("CMAKE_BUILD_TYPE" in cache, "the preset sets it")
    }

    @Test
    fun `release builds use their preset, or the same one as Release`() {
        val project = project()
        assertTrue("--preset=release" in plan(project, BuildType.RELEASE).configure)
        val same = plan(project.with { copy(cmakeReleasePreset = "") }, BuildType.RELEASE)
        assertTrue("--preset=debug" in same.configure)
        assertEquals("Release", cmakeCache(same)["CMAKE_BUILD_TYPE"])
        assertEquals("debug-release", same.artifactSearchRoot?.name)
    }

    @Test
    fun `run tests builds the preset the tests need`() {
        val project = project()
        val plan = plan(project, allTargets = true)
        assertTrue("--preset=test" in plan.configure)
        assertEquals(File(project.root, "build/test"), plan.artifactSearchRoot)
        assertEquals(File(project.root, "build/test"), ProgramTargets.testBuildDirectory(project))
        val plain = project.with { copy(cmakePreset = "") }
        assertEquals(File(project.root, "build/debug"), ProgramTargets.testBuildDirectory(plain))
    }

    @Test
    fun `without a preset nothing changes, even when the project has presets`() {
        val plan = plan(project().with { copy(cmakePreset = "") })
        assertFalse(plan.configure.any { it.startsWith("--preset") || it == "--fresh" })
        assertEquals("Debug", cmakeCache(plan)["CMAKE_BUILD_TYPE"])
        assertFalse("NATIVEFORGE_PRESET" in cmakeCache(plan))
    }

    @Test
    fun `a preset's Makefiles generator is kept and any other falls back to the project's`() {
        val project = project().with { copy(cmakePreset = "make") }
        fake.make.apply { parentFile.mkdirs(); writeText("") }
        val make = plan(project)
        assertEquals("Unix Makefiles", make.configure[make.configure.indexOf("-G") + 1])
        assertEquals(fake.make.path, cmakeCache(make)["CMAKE_MAKE_PROGRAM"])
        val multi = plan(project.with { copy(cmakePreset = "multi") })
        assertEquals("Ninja", multi.configure[multi.configure.indexOf("-G") + 1])
    }

    @Test
    fun `odd preset names stay inside the build folder`() {
        fun folder(name: String) = CMakeBuildSystem.buildDirectory(project().with { copy(cmakePreset = name) }, BuildType.DEBUG)
        val build = File(root, "app/build")
        assertEquals(File(build, "preset-.._x"), folder("../x"))
        assertEquals(File(build, "preset-.nativeforge"), folder(".nativeforge"))
        assertEquals(File(build, "preset-web"), folder("web"))
        assertEquals(File(build, "a_b"), folder("a/b"))
    }

    @Test
    fun `a folder configured with another preset or generator starts over`() {
        val dir = File(root, "cache").apply { mkdirs() }
        assertFalse(CMakeBuildSystem.needsFreshConfigure(dir, CMakeGenerator.NINJA, "debug"))
        File(dir, "CMakeCache.txt").writeText("CMAKE_GENERATOR:INTERNAL=Ninja\nNATIVEFORGE_PRESET:STRING=debug\n")
        assertFalse(CMakeBuildSystem.needsFreshConfigure(dir, CMakeGenerator.NINJA, "debug"))
        assertTrue(CMakeBuildSystem.needsFreshConfigure(dir, CMakeGenerator.NINJA, ""))
        assertTrue(CMakeBuildSystem.needsFreshConfigure(dir, CMakeGenerator.MAKEFILES, "debug"))
        File(dir, "CMakeCache.txt").writeText("CMAKE_GENERATOR:INTERNAL=Ninja\n")
        assertFalse(CMakeBuildSystem.needsFreshConfigure(dir, CMakeGenerator.NINJA, ""))
    }

    /** The build machine's own CMake, clang and Ninja. */
    private object HostToolchain : Toolchain {
        private val path = System.getenv("PATH").orEmpty()
        private fun tool(name: String) =
            path.split(File.pathSeparator).map { File(it, name) }.firstOrNull { it.canExecute() } ?: File("/usr/bin", name)

        override val abi = Abi.X86_64
        override val apiLevel = 24
        override val cCompiler = tool("clang")
        override val cxxCompiler = tool("clang++")
        override val cmake = tool("cmake")
        override val ninja = tool("ninja")
        override val make = tool("make")
        override val shell = File("/bin/sh")
        override val parallelJobs = 2
        override fun environment() = mapOf("PATH" to path)
        override fun baseCompileFlags() = listOf("-DFROM_NATIVEFORGE=7")
        override fun baseLinkFlags() = emptyList<String>()
        override fun runtimeLibraries() = emptyList<File>()
        override fun missingComponents() = listOf(cCompiler, cxxCompiler, cmake, ninja).filterNot { it.canExecute() }.map { it.name }
        fun version() = ProcessBuilder(cmake.path, "--version").start().inputStream.bufferedReader().readText()
            .substringAfter("version ").split('.').take(2).mapNotNull { it.trim().toIntOrNull() }
    }

    private fun build(project: Project, type: BuildType = BuildType.DEBUG, allTargets: Boolean = false): BuildEvent.Finished = runBlocking {
        val packages = listOf(NativeDependency("lib", cmakePrefixes = listOf(File(root, "nf prefix"))))
        val request = BuildRequest(project, HostToolchain, type, packages, allTargets)
        val events = BuildExecutor(JvmProcessRunner()).execute(CMakeBuildSystem().plan(request)).toList()
        val finished = assertIs<BuildEvent.Finished>(events.last())
        assertTrue(finished.result.success, events.filterIsInstance<BuildEvent.Output>().joinToString("\n") { it.line })
        finished
    }

    private fun run(finished: BuildEvent.Finished): String =
        ProcessBuilder(finished.result.artifact!!.file.path).start().inputStream.bufferedReader().readText().trim()

    @Test
    fun `real CMake joins the preset with NativeForge's toolchain`() {
        assumeTrue(HostToolchain.missingComponents().isEmpty())
        assumeTrue(HostToolchain.version().let { it[0] > 3 || it[1] >= 24 })
        val project = project()

        // Twice: the joined flags must not grow with every configure.
        repeat(2) { assertEquals("preset=5 nativeforge=7 env=1 NDEBUG=0", run(build(project))) }
        val cache = File(project.root, "build/debug/CMakeCache.txt").readLines()
        val flags = cache.first { it.startsWith("CMAKE_CXX_FLAGS:") }
        assertEquals(1, Regex("FROM_PRESET").findAll(flags).count(), flags)
        assertEquals(1, Regex("FROM_NATIVEFORGE").findAll(flags).count(), flags)
        assertEquals("${File(root, "nf prefix").path};/preset/prefix", cache.first { it.startsWith("CMAKE_PREFIX_PATH:") }.substringAfter('='))
        assertTrue(File(project.root, "build/debug/compile_commands.json").isFile)

        assertEquals("preset=0 nativeforge=7 env=0 NDEBUG=1", run(build(project, BuildType.RELEASE)))
        assertFalse(build(project, allTargets = true).result.artifact != null)
        assertTrue(ProgramTargets.testBuildDirectory(project).resolve("CTestTestfile.cmake").readText().contains("add_test"))

        // The same folder without the preset keeps nothing of it.
        assertEquals("preset=0 nativeforge=7 env=0 NDEBUG=0", run(build(project.with { copy(cmakePreset = "") })))
    }

    private companion object {
        val FILES = mapOf(
            CMakePresets.FILE_NAME to """
                {"version": 3, "configurePresets": [
                  {"name": "base", "hidden": true, "binaryDir": "${'$'}{sourceDir}/out/${'$'}{presetName}"},
                  {"name": "debug", "inherits": "base", "environment": {"SEEN": "${'$'}env{NATIVEFORGE}"}, "cacheVariables": {
                    "CMAKE_BUILD_TYPE": "Debug", "CMAKE_CXX_COMPILER": "no-such-compiler", "CMAKE_CXX_COMPILER_LAUNCHER": "no-such-cache",
                    "CMAKE_CXX_FLAGS": "-DFROM_PRESET=5 -DSEEN=${'$'}penv{NATIVEFORGE}", "CMAKE_PREFIX_PATH": "/preset/prefix"}},
                  {"name": "release", "inherits": "base", "cacheVariables": {"CMAKE_BUILD_TYPE": "Release"}},
                  {"name": "test", "inherits": "base", "cacheVariables": {"CMAKE_BUILD_TYPE": "Debug", "BUILD_TESTS": true}},
                  {"name": "make", "inherits": "base", "generator": "Unix Makefiles"},
                  {"name": "multi", "inherits": "base", "generator": "Ninja Multi-Config"}],
                 "testPresets": [{"name": "test", "configurePreset": "test"}]}
            """.trimIndent(),
            "CMakeLists.txt" to """
                cmake_minimum_required(VERSION 3.21)
                project(app CXX)
                add_executable(app src/main.cpp)
                set_target_properties(app PROPERTIES OUTPUT_NAME app.elf RUNTIME_OUTPUT_DIRECTORY bin)
                if(BUILD_TESTS)
                  enable_testing()
                  add_test(NAME runs COMMAND app)
                endif()
            """.trimIndent(),
            "src/main.cpp" to """
                #include <cstdio>
                #ifndef FROM_PRESET
                #define FROM_PRESET 0
                #define SEEN 0
                #endif
                #ifdef NDEBUG
                #define OPTIMIZED 1
                #else
                #define OPTIMIZED 0
                #endif
                int main() { std::printf("preset=%d nativeforge=%d env=%d NDEBUG=%d\n", FROM_PRESET, FROM_NATIVEFORGE, SEEN, OPTIMIZED); }
            """.trimIndent(),
        )
    }
}
