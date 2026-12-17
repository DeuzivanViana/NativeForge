package io.nativeforge.core.toolchain

import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals

class LibraryConflictsTest {

    private val root: File = Files.createTempDirectory("nf-conflicts").toFile()
    private val prefix = File(root, "usr/lib").apply { mkdirs() }
    private val system = File(root, "system/lib64").apply { mkdirs() }
    private val conflicts = LibraryConflicts(prefix, system)
    private val base = mapOf("LD_LIBRARY_PATH" to prefix.path, "HOME" to "/data/home")

    private fun library(dir: File, name: String, soname: String?, vararg exported: String) =
        File(dir, name).apply { writeBytes(TestLibrary.build(soname, exported.toList())) }

    /** Termux's xz and Android's LZMA SDK: one file name, other sonames and functions. */
    private fun lzma() {
        library(prefix, "liblzma.so", "liblzma.so.5", "lzma_code", "lzma_end")
        library(system, "liblzma.so", "liblzma.so", "CrcGenerateTable", "Xzs_Construct")
    }

    @Test
    fun `the system copy is preloaded when the two copies share a name and nothing else`() {
        lzma()
        val env = conflicts.environment(base, needed = listOf("libEGL.so", "libandroid.so"))
        assertEquals(File(system, "liblzma.so").path, env["LD_PRELOAD"])
        assertEquals(prefix.path, env["LD_LIBRARY_PATH"])
    }

    @Test
    fun `a program linked with Termux's copy keeps it`() {
        lzma()
        assertEquals(base, conflicts.environment(base, needed = listOf("liblzma.so")))
    }

    @Test
    fun `libraries that export the same functions are left alone`() {
        // OpenSSL in Termux and BoringSSL in Android: preloading Android's would replace the
        // functions Termux's curl and python call.
        library(prefix, "libssl.so", "libssl.so.3", "SSL_new", "OPENSSL_init_ssl")
        library(system, "libssl.so", "libssl.so", "SSL_new", "SSL_CTX_new")
        assertEquals(base, conflicts.environment(base, needed = emptyList()))
    }

    @Test
    fun `a Termux library loaded by its file name is left alone`() {
        // Termux's libcurl has the soname libcurl.so, so Termux programs load it by that name.
        library(prefix, "libcurl.so", "libcurl.so", "curl_easy_init")
        library(system, "libcurl.so", "libcurl.so", "android_curl_only")
        assertEquals(base, conflicts.environment(base, needed = emptyList()))
    }

    @Test
    fun `nothing is preloaded without Termux's copy`() {
        library(system, "liblzma.so", "liblzma.so", "CrcGenerateTable")
        assertEquals(base, conflicts.environment(base, needed = emptyList()))
    }

    @Test
    fun `files that are not ELF libraries are ignored`() {
        File(prefix, "libc++.so").writeText("INPUT(-lc++_shared)\n")
        library(system, "libc++.so", "libc++.so", "_ZNSt3__14cout")
        assertEquals(base, conflicts.environment(base, needed = emptyList()))
    }

    @Test
    fun `an existing preload is kept after the system libraries`() {
        lzma()
        val env = conflicts.environment(base + ("LD_PRELOAD" to "/data/hook.so"), needed = emptyList())
        assertEquals("${File(system, "liblzma.so").path}:/data/hook.so", env["LD_PRELOAD"])
    }

    @Test
    fun `the conflicts found are listed by name`() {
        lzma()
        library(prefix, "libssl.so", "libssl.so.3", "SSL_new")
        library(system, "libssl.so", "libssl.so", "SSL_new")
        assertEquals(listOf("liblzma.so"), conflicts.systemFirst())
    }
}
