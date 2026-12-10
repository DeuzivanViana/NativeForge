package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.CompilerWrappers
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class CompilerWrappersTest {
    private val root = Files.createTempDirectory("nf-wrappers").toFile()

    @Test
    fun `wrappers are executable and an unchanged one keeps its modification time`() {
        val dir = File(root, "p").apply { mkdirs() }
        File(dir, "Makefile").writeText("all:\n")
        val request = BuildRequest(Project(dir, ProjectConfig(name = "p", buildSystem = BuildSystemKind.MAKE)), FakeToolchain(File(root, "toolchain")))

        val bin = CompilerWrappers.write(request)
        val gcc = File(bin, "gcc")
        assertTrue(gcc.canExecute())
        assertEquals(CompilerWrappers.script(request, cxx = false), gcc.readText())

        val stamp = gcc.lastModified() - 10_000
        gcc.setLastModified(stamp)
        CompilerWrappers.write(request)
        assertEquals(stamp, gcc.lastModified())
        assertTrue(gcc.canExecute())
        assertEquals(listOf("c++", "cc", "clang", "clang++", "g++", "gcc"), bin.list()!!.sorted())
    }
}
