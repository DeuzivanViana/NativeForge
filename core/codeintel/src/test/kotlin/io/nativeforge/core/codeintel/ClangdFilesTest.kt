package io.nativeforge.core.codeintel

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.Toolchain
import org.junit.Assume.assumeTrue
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class ClangdFilesTest {

    private val root: File = Files.createTempDirectory("nf-clangd-files").toFile()
    private val request = BuildRequest(Project(root, ProjectConfig(name = "demo")), NoToolchain(root))

    @Test
    fun `the index lives next to the compilation database`() {
        val database = ClangdFiles.databaseDirectory(request)
        assertEquals(File(database, ".cache/clangd"), ClangdFiles.indexDirectory(request))
    }

    @Test
    fun `clearing the index keeps the compilation database`() {
        val database = ClangdFiles.databaseDirectory(request).apply { mkdirs() }
        val commands = File(database, "compile_commands.json").apply { writeText("[]") }
        val shard = File(ClangdFiles.indexDirectory(request), "index/main.c.0123.idx").apply {
            parentFile.mkdirs()
            writeText("shard")
        }

        assertTrue(ClangdFiles.clearIndex(request))

        assertFalse(shard.exists())
        assertFalse(ClangdFiles.indexDirectory(request).exists())
        assertTrue(commands.isFile)
    }

    @Test
    fun `clearing an index that does not exist succeeds`() {
        assertTrue(ClangdFiles.clearIndex(request))
    }

    @Test
    fun `clearing the index never follows a link out of it`() {
        val outside = Files.createTempDirectory("nf-outside").toFile()
        val kept = File(outside, "source.c").apply { writeText("int main(void) { return 0; }") }
        val index = ClangdFiles.indexDirectory(request).apply { mkdirs() }
        val link = File(index, "link")
        val linked = runCatching { Files.createSymbolicLink(link.toPath(), outside.toPath()) }.isSuccess
        assumeTrue("symbolic links are not supported here", linked)

        assertTrue(ClangdFiles.clearIndex(request))

        assertFalse(index.exists())
        assertTrue(kept.isFile)
    }

    @Test
    fun `unchanged clangd files keep their modification time`() {
        val home = File(root, "home")
        ClangdFiles.writeUserConfig(home, listOf("--target=aarch64-linux-android24"), CodeIntelOptions())
        val config = File(home, ".config/clangd/config.yaml")
        val database = File(ClangdFiles.writeDatabase(request), "compile_commands.json")
        val stamp = System.currentTimeMillis() - 10_000
        config.setLastModified(stamp)
        database.setLastModified(stamp)

        ClangdFiles.writeUserConfig(home, listOf("--target=aarch64-linux-android24"), CodeIntelOptions())
        ClangdFiles.writeDatabase(request)
        assertEquals(stamp, config.lastModified())
        assertEquals(stamp, database.lastModified())

        ClangdFiles.writeUserConfig(home, listOf("--target=aarch64-linux-android24"), CodeIntelOptions(clangTidy = true))
        assertTrue("bugprone-*" in config.readText())
        assertTrue(config.lastModified() > stamp)
    }

    @Test
    fun `a meson project gives clangd the database meson wrote`() {
        val dir = File(root, "mesonproj")
        val meson = BuildRequest(Project(dir, ProjectConfig(name = "m", buildSystem = io.nativeforge.core.project.model.BuildSystemKind.MESON)), NoToolchain(root))
        val written = """[{"directory": "x", "file": "main.c", "command": "cc main.c"}]"""
        File(dir, "build/debug-meson/compile_commands.json").apply { parentFile.mkdirs(); writeText(written) }
        assertEquals(written, File(ClangdFiles.writeDatabase(meson), "compile_commands.json").readText())
    }

    /** Only paths matter here: nothing is compiled. */
    private class NoToolchain(dir: File) : Toolchain {
        override val abi = Abi.ARM64_V8A
        override val apiLevel = 24
        override val cCompiler = File(dir, "bin/clang")
        override val cxxCompiler = File(dir, "bin/clang++")
        override val cmake = File(dir, "bin/cmake")
        override val ninja = File(dir, "bin/ninja")
        override val make = File(dir, "bin/make")
        override val shell = File("/bin/sh")
        override fun environment() = emptyMap<String, String>()
        override fun baseCompileFlags() = emptyList<String>()
        override fun baseLinkFlags() = emptyList<String>()
        override fun runtimeLibraries() = emptyList<File>()
        override fun missingComponents() = emptyList<String>()
    }
}
