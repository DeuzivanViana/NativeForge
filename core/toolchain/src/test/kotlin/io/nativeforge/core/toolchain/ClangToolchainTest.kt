package io.nativeforge.core.toolchain

import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class ClangToolchainTest {

    private val layout = ToolchainLayout(File("/data/user/0/io.nativeforge/files"))
    private val toolchain = ClangToolchain(layout, Abi.ARM64_V8A, apiLevel = 24)

    @Test
    fun `compile flags target the device abi and sysroot`() {
        val flags = toolchain.baseCompileFlags()
        assertTrue("--target=aarch64-linux-android24" in flags)
        assertTrue("--sysroot=/data/user/0/io.nativeforge/files" in flags)
    }

    @Test
    fun `environment exposes the prefix to child processes`() {
        val env = toolchain.environment()
        assertEquals("/data/user/0/io.nativeforge/files/usr/lib", env["LD_LIBRARY_PATH"])
        assertTrue(env.getValue("PATH").startsWith("/data/user/0/io.nativeforge/files/usr/bin"))
    }

    @Test
    fun `built programs run with the system copy of libraries Termux shadows`() {
        val local = ToolchainLayout(kotlin.io.path.createTempDirectory("nf-clang-run").toFile())
        val system = kotlin.io.path.createTempDirectory("nf-system").toFile()
        File(local.libDir, "liblzma.so").apply { parentFile.mkdirs() }
            .writeBytes(TestLibrary.build("liblzma.so.5", listOf("lzma_code")))
        File(system, "liblzma.so").writeBytes(TestLibrary.build("liblzma.so", listOf("CrcGenerateTable")))
        val clang = ClangToolchain(local, Abi.ARM64_V8A, systemLibraries = system)

        val env = clang.programEnvironment(needed = listOf("libandroid.so"))
        assertEquals(File(system, "liblzma.so").path, env["LD_PRELOAD"])
        assertEquals(clang.environment(), env - "LD_PRELOAD")
        assertEquals(clang.environment(), clang.programEnvironment(needed = listOf("liblzma.so")))
    }

    @Test
    fun `python finds its standard library`() {
        // A program that embeds Python (Cython) is not in the prefix, so it cannot find it alone.
        assertEquals("/data/user/0/io.nativeforge/files/usr", toolchain.environment()["PYTHONHOME"])
    }

    @Test
    fun `preferred abi follows device order`() {
        assertEquals(Abi.ARM64_V8A, Abi.preferred(listOf("arm64-v8a", "armeabi-v7a")))
        assertEquals(Abi.X86_64, Abi.preferred(listOf("mips", "x86_64")))
    }

    @Test
    fun `lld, ccache and their settings are picked up from the prefix`() {
        val files = java.nio.file.Files.createTempDirectory("nf-clang").toFile()
        val local = ToolchainLayout(files)
        val clang = ClangToolchain(local, Abi.ARM64_V8A)
        kotlin.test.assertNull(clang.compilerCache)
        kotlin.test.assertFalse(clang.supportsThinLto)
        kotlin.test.assertFalse("-fuse-ld=lld" in clang.baseLinkFlags())

        local.binDir.mkdirs()
        File(local.binDir, "ccache").writeText("")
        File(local.binDir, "ld.lld").writeText("")
        assertEquals(File(local.binDir, "ccache"), clang.compilerCache)
        assertTrue(clang.supportsThinLto)
        assertTrue("-fuse-ld=lld" in clang.baseLinkFlags())
        assertEquals(File(local.homeDir, ".cache/ccache").path, clang.environment()["CCACHE_DIR"])
    }

    @Test
    fun `prepare writes the driver config files once and keeps them while unchanged`() {
        val files = java.nio.file.Files.createTempDirectory("nf-clang-cfg").toFile()
        val local = ToolchainLayout(files)
        local.binDir.mkdirs()
        File(local.binDir, "clang").writeText("")
        val clang = ClangToolchain(local, Abi.ARM64_V8A, apiLevel = 24)
        clang.prepare()
        val cfg = File(local.binDir, "clang++.cfg")
        assertTrue("--target=aarch64-linux-android24" in cfg.readText())

        val stamp = cfg.lastModified() - 10_000
        cfg.setLastModified(stamp)
        clang.prepare()
        assertEquals(stamp, cfg.lastModified())

        ClangToolchain(local, Abi.ARM64_V8A, apiLevel = 26).prepare()
        assertTrue("--target=aarch64-linux-android26" in cfg.readText())
    }
}
