package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

/** What a hostile nativeforge.json can put on a command line. */
class UntrustedConfigTest {
    private val root: File = Files.createTempDirectory("nf-untrusted").toFile()

    @Test
    fun `only flags that change how sources are read reach clangd`() {
        val harmless = listOf("-DA=1", "-D", "B", "-Iinc", "-isystem", "ext", "-Wall", "-Wno-error=format", "-std=c++20", "-fno-rtti")
        assertEquals(harmless, EditorFlags.safe(harmless))
        val hostile = listOf(
            "-MJ", "/x", "-Xclang", "-diagnostic-log-file", "-Xclang", "/x", "-fmodules-cache-path=/x", "@flags", "-Wp,-MD,/x",
            "-fplugin=./evil.so", "-o", "/x", "-D", "@flags", "-I", "-MJ", "/x", "--config=/x", "-D",
        )
        assertEquals(emptyList(), EditorFlags.safe(hostile))
    }

    @Test
    fun `the database of an untrusted project leaves its risky flags out`() {
        File(root, "src").mkdirs()
        File(root, "src/main.c").writeText("int main(void) { return 0; }")
        val project = Project(root, ProjectConfig(name = "x", compilerFlags = listOf("-DOK", "-MJ", "/victim")))
        fun arguments(trusted: Boolean) = CompileDatabase.commands(BuildRequest(project, FakeToolchain(root), trusted = trusted)).single().arguments
        assertTrue("-DOK" in arguments(false) && "-MJ" !in arguments(false) && "/victim" !in arguments(false))
        assertTrue("-MJ" in arguments(true))
    }

    @Test
    fun `target names are neither options nor paths out of the build folder`() {
        listOf("CMakeLists.txt", "Makefile", "build.ninja").forEach { File(root, it).writeText("") }
        fun plan(config: ProjectConfig) = BuildSystemRegistry.default().get(config.buildSystem).plan(BuildRequest(Project(root, config), FakeToolchain(root)))
        val base = ProjectConfig(name = "x")
        listOf(
            base.copy(buildSystem = BuildSystemKind.MAKE, buildTarget = "--eval=x"),
            base.copy(buildSystem = BuildSystemKind.NINJA, buildTarget = " -fother.ninja"),
            base.copy(buildSystem = BuildSystemKind.CMAKE, cmakeTarget = "--install"),
            base.copy(buildSystem = BuildSystemKind.CMAKE, runTarget = "../../../usr/bin/sh"),
        ).forEach { config ->
            val error = assertFailsWith<IllegalArgumentException>(config.toString()) { plan(config) }
            assertTrue("target" in error.message.orEmpty(), error.message)
        }
        plan(base.copy(buildSystem = BuildSystemKind.CMAKE, cmakeTarget = "my-app"))
    }
}
