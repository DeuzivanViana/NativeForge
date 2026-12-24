package io.nativeforge.core.toolchain

import java.io.File
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** Shell scripts stand in for ccache and clang (builtins only: PATH is the prefix); each run adds a line to `runs`. */
class CompilerCacheCheckTest {
    private val files: File = Files.createTempDirectory("nf-ccache").toFile()
    private val layout = ToolchainLayout(files)
    private val runs = File(files, "runs")
    private val ccache = File(layout.binDir, "ccache")

    init {
        script("clang", ": > \"$4\"")
        script("clang++", "exit 0")
    }

    @AfterTest
    fun tearDown() {
        files.deleteRecursively()
    }

    private fun script(name: String, body: String) = File(layout.binDir, name).apply {
        parentFile.mkdirs()
        writeText("#!/bin/sh\necho $name >> '$runs'\n$body\n")
        setExecutable(true)
    }

    private fun runs(name: String) = if (runs.isFile) runs.readLines().count { it == name } else 0

    /** A toolchain as a newly started app has it. */
    private fun prepared() = ClangToolchain(layout, Abi.ARM64_V8A).apply { prepare() }

    @Test
    fun `a ccache that works is used and checked only once`() {
        script("ccache", "exec \"$@\"")
        repeat(2) {
            val toolchain = prepared()
            assertEquals(ccache, toolchain.compilerCache)
            assertEquals(emptyList(), toolchain.warnings)
        }
        assertEquals(1, runs("ccache"))
        assertEquals(emptyList(), layout.tmpDir.list().orEmpty().toList(), "nothing is left behind")
    }

    @Test
    fun `a ccache that crashes is left out, with a note`() {
        script("ccache", "kill -ILL $$")
        val toolchain = prepared()
        assertNull(toolchain.compilerCache)
        assertEquals(listOf(ClangToolchain.CCACHE_BROKEN), toolchain.warnings)
        toolchain.prepare()
        assertEquals(1, runs("ccache"), "not on every build")

        // The next start of the app knows it before any build, and looks again when it builds.
        assertNull(ClangToolchain(layout, Abi.ARM64_V8A).compilerCache)
        assertNull(prepared().compilerCache)
        assertEquals(2, runs("ccache"))
    }

    @Test
    fun `an updated ccache is checked again`() {
        script("ccache", "kill -ILL $$")
        val toolchain = prepared()
        assertNull(toolchain.compilerCache)
        script("ccache", "exec \"$@\" # fixed")
        toolchain.prepare()
        assertEquals(ccache, toolchain.compilerCache)
    }

    @Test
    fun `ccache is not blamed when the compiler fails too or nothing crashed`() {
        script("ccache", "exit 1")
        assertEquals(ccache, prepared().compilerCache)

        script("ccache", "kill -ILL $$")
        script("clang", "kill -ILL $$")
        assertEquals(ccache, prepared().compilerCache)
    }

    @Test
    fun `a ccache that hangs is given up on without blaming it`() {
        script("ccache", "while :; do :; done")
        val check = CompilerCacheCheck(ccache, File(files, "stamp"), layout.tmpDir, { command, environment ->
            io.nativeforge.core.common.process.ExecCommand(command, environment)
        }, timeoutSeconds = 1)
        val start = System.nanoTime()
        check.check(File(layout.binDir, "clang"), emptyMap())
        assertTrue(System.nanoTime() - start < 20_000_000_000)
        assertEquals(false, check.isBroken)
    }
}
