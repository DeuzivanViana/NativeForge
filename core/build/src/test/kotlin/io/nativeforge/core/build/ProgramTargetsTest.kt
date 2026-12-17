package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.ProgramTargets
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.NativeDependency
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ProgramTargetsTest {

    private val root: File = Files.createTempDirectory("nf-targets").toFile()
    private val toolchain = FakeToolchain(File(root, "toolchain"))
    private fun project(kind: BuildSystemKind) = Project(File(root, kind.name), ProjectConfig(name = "p", buildSystem = kind))

    @Test
    fun `cmake and meson have programs and tests, the others do not`() {
        assertTrue(ProgramTargets.supports(BuildSystemKind.CMAKE) && ProgramTargets.supports(BuildSystemKind.MESON))
        assertFalse(ProgramTargets.supports(BuildSystemKind.MAKE) || ProgramTargets.supports(BuildSystemKind.SINGLE))
        assertNull(ProgramTargets.programs(project(BuildSystemKind.MAKE)))
    }

    @Test
    fun `meson tests run with meson test in its own build folder`() {
        val meson = project(BuildSystemKind.MESON)
        val dir = ProgramTargets.buildDirectory(meson)
        assertEquals("debug-meson", dir.name)
        assertNull(ProgramTargets.testCommand(BuildRequest(meson, toolchain), dir), "no meson package installed")
        val script = File(root, "meson.py").apply { writeText("") }
        val command = ProgramTargets.testCommand(BuildRequest(meson, toolchain, dependencies = listOf(NativeDependency("meson", tools = mapOf("meson" to script)))), dir)!!
        assertEquals(listOf(toolchain.python.path, script.path, "test"), command.take(3))
        assertEquals(toolchain.ctest.path, ProgramTargets.testCommand(BuildRequest(project(BuildSystemKind.CMAKE), toolchain), dir)!!.first())
    }
}
