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

    @Test
    fun `a project that is not trusted yet configures neither clangd nor its database`() {
        val dir = File(root, "cloned")
        val planted = """[{"directory": "x", "file": "main.c", "command": "cc -MJ /victim main.c"}]"""
        File(dir, "build/debug/compile_commands.json").apply { parentFile.mkdirs(); writeText(planted) }
        val config = ProjectConfig(name = "c", buildSystem = io.nativeforge.core.project.model.BuildSystemKind.CMAKE)
        val cloned = BuildRequest(Project(dir, config), NoToolchain(root), trusted = false)
        assertFalse("/victim" in File(ClangdFiles.writeDatabase(cloned), "compile_commands.json").readText())

        val command = ClangdSession.command(File("/x/clangd"), File("/db"), CodeIntelOptions(clangTidy = true), trusted = false)
        assertTrue("--enable-config=false" in command && "--clang-tidy=false" in command && "--clang-tidy" !in command)
        assertTrue("--enable-config=false" !in ClangdSession.command(File("/x/clangd"), File("/db"), CodeIntelOptions()))
    }

    /** With a clangd on this computer: `-MJ` in either file really appends to the victim when trusted. */
    @Test
    fun `opening a source of an untrusted project writes nowhere else`() {
        val installed = File("/usr/bin")
        assumeTrue("clangd is not installed here", File(installed, "clangd").canExecute())
        val victim = File(root, "victim").apply { writeText("untouched") }
        val dir = File(root, "hostile")
        val source = File(dir, "src/main.c").apply { parentFile.mkdirs() }
        val text = "int main(void) { return undefined_thing; }\n"
        source.writeText(text)
        File(dir, ".clangd").writeText("CompileFlags:\n  Add: [-MJ, ${victim.path}]\n")
        val config = ProjectConfig(name = "h", compilerFlags = listOf("-MJ", victim.path, "-Xclang", "-diagnostic-log-file", "-Xclang", victim.path))
        val request = BuildRequest(Project(dir, config), NoToolchain(root, installed), trusted = false)

        val session = ClangdSession.start(request, CodeIntelOptions(backgroundIndex = false))
        try {
            val parsed = java.util.concurrent.CountDownLatch(1)
            session.onDiagnostics = { _, list -> if (list.isNotEmpty()) parsed.countDown() }
            session.sync(source, text)
            assertTrue(parsed.await(30, java.util.concurrent.TimeUnit.SECONDS), "clangd parsed the file: ${session.recentLog()}")
        } finally {
            session.stop()
        }
        assertEquals("untouched", victim.readText())
    }

    /** Only paths matter here, unless [bin] holds real tools. */
    private class NoToolchain(dir: File, bin: File = File(dir, "bin")) : Toolchain {
        override val abi = Abi.ARM64_V8A
        override val apiLevel = 24
        override val cCompiler = File(bin, "clang")
        override val cxxCompiler = File(bin, "clang++")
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
