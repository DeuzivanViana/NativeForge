package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.system.PackageLibraries
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.NativeDependency
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals

class PackageLibrariesTest {
    private val root: File = Files.createTempDirectory("nf-libs").toFile()
    private val toolchain = FakeToolchain(File(root, "toolchain"))
    private val project = Project(File(root, "p"), ProjectConfig(name = "p"))

    @Test
    fun `zlib is linked against the device's copy, not Termux's libz so 1`() {
        val system = File(root, "system/lib64").apply { mkdirs() }
        File(system, "libz.so").writeBytes(TestElf.build(soname = "libz.so"))
        val libraries = PackageLibraries(BuildRequest(project, toolchain), systemDirectory = system)
        assertEquals(File(system, "libz.so").path, libraries.link("z"))
        assertEquals("-lEGL", libraries.link("EGL"), "other system libraries are not shadowed by Termux")
    }

    @Test
    fun `without the device's copy zlib is left to the linker`() {
        val libraries = PackageLibraries(BuildRequest(project, toolchain), systemDirectory = File(root, "none"))
        assertEquals("-lz", libraries.link("z"))
    }

    @Test
    fun `a later package's folder is searched first, like its -L flag`() {
        val a = File(root, "a").apply { mkdirs() }.also { File(it, "libfoo.a").writeText("!<arch>\n") }
        val b = File(root, "b").apply { mkdirs() }.also { File(it, "libfoo.so").writeBytes(TestElf.build(soname = "libfoo.so")) }
        val deps = listOf(NativeDependency("a", libraryDirectories = listOf(a)), NativeDependency("b", libraryDirectories = listOf(b)))
        val libraries = PackageLibraries(BuildRequest(project, toolchain, dependencies = deps), systemDirectory = File(root, "none"))
        assertEquals(File(b, "libfoo.so").path, libraries.link("foo"))
        assertEquals(mapOf("foo" to File(b, "libfoo.so")), libraries.packageLibraries())
        assertEquals("-Wl,--as-needed", libraries.rewrite("-Wl,--as-needed"))
    }
}
