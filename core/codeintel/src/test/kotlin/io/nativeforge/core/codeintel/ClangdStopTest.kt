package io.nativeforge.core.codeintel

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.Toolchain
import java.io.File
import java.nio.file.Files
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** A clangd that hangs must still end: each one left behind keeps hundreds of MB on the phone. */
class ClangdStopTest {
    private val root: File = Files.createTempDirectory("nf-clangd-stop").toFile()
    private val request = BuildRequest(Project(root, ProjectConfig(name = "demo")), ScriptToolchain(root))
    private val pid = File(root, "pid")

    /** A clangd that ignores SIGTERM and stops reading its input after [greeting], which runs first. */
    private fun hangingClangd(greeting: String = "") {
        request.toolchain.clangd.apply {
            parentFile.mkdirs()
            writeText("#!/bin/sh\ntrap '' TERM\necho ${"$$"} > '${pid.path}'\n$greeting\nwhile :; do sleep 0.2; done\n")
            setExecutable(true)
        }
    }

    private fun isRunning() = ProcessBuilder("kill", "-0", pid.readText().trim()).start().waitFor() == 0

    private fun assertEnds() {
        val deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(8)
        while (isRunning() && System.nanoTime() < deadline) Thread.sleep(50)
        assertFalse(isRunning(), "clangd is still running")
    }

    @AfterTest
    fun cleanUp() {
        if (pid.isFile) ProcessBuilder("kill", "-9", pid.readText().trim()).start().waitFor()
    }

    @Test
    fun `a clangd that ignores the request to stop is killed`() {
        hangingClangd()
        assertFailsWith<IllegalStateException> { ClangdSession.start(request, CodeIntelOptions(), timeoutMillis = 500) }
        assertEnds()
    }

    @Test
    fun `stopping does not wait for a clangd that no longer reads`() {
        val answer = """{"jsonrpc":"2.0","id":1,"result":{"capabilities":{}}}"""
        // Waits for the request: an answer that comes before it belongs to nothing and is dropped.
        hangingClangd("read -r header; printf 'Content-Length: ${answer.length}\\r\\n\\r\\n%s' '$answer'")
        val session = ClangdSession.start(request, CodeIntelOptions(), timeoutMillis = 10_000)
        // More than a pipe holds: this thread blocks in the middle of the message.
        val typing = thread(isDaemon = true) { runCatching { session.sync(File(root, "a.c"), "x".repeat(1_000_000)) } }
        Thread.sleep(300)
        assertTrue(typing.isAlive)

        CompletableFuture.runAsync { session.stop() }.get(10, TimeUnit.SECONDS)
        assertEnds()
        typing.join(5_000)
        assertFalse(typing.isAlive, "the editor's thread is still blocked")
    }

    private class ScriptToolchain(dir: File) : Toolchain {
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
