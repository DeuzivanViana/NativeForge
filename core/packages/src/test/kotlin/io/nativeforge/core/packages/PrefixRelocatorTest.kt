package io.nativeforge.core.packages

import io.nativeforge.core.packages.install.PrefixRelocator
import io.nativeforge.core.toolchain.ToolchainLayout
import org.junit.Assume.assumeTrue
import java.io.File
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.Paths
import kotlin.test.Test
import kotlin.test.assertEquals

/**
 * Termux packages name Termux's own folder (`/data/data/com.termux/files`). When the Termux app
 * is installed too, that folder exists but belongs to another app, so anything that still points
 * there fails with "Permission denied" (pip's certificate bundle did). Every such path must
 * point into NativeForge's own folder after install.
 */
class PrefixRelocatorTest {

    private val root: File = Files.createTempDirectory("nf-relocate").toFile()
    private val newFiles = "/data/user/0/io.github.deuzivanviana.nativeforge/files"
    private val relocator = PrefixRelocator(ToolchainLayout.TERMUX_FILES, newFiles)

    private fun link(relative: String, target: String): Path {
        val path = File(root, relative).toPath()
        Files.createDirectories(path.parent)
        val created = runCatching { Files.createSymbolicLink(path, Paths.get(target)) }.isSuccess
        assumeTrue("symbolic links are not supported here", created)
        return path
    }

    @Test
    fun `rewrites the prefix inside text files`() {
        File(root, "bin/tool").apply { parentFile.mkdirs() }
            .writeText("#!${ToolchainLayout.TERMUX_PREFIX}/bin/sh\n")

        relocator.relocate(root, listOf("bin/tool"))

        assertEquals("#!$newFiles/usr/bin/sh\n", File(root, "bin/tool").readText())
    }

    @Test
    fun `points absolute links into the Termux folder at NativeForge's folder`() {
        // pip's bundled certifi reads this file; in Termux it is the system certificate bundle.
        val cacert = "lib/python3.14/site-packages/pip/_vendor/certifi/cacert.pem"
        val path = link(cacert, "${ToolchainLayout.TERMUX_PREFIX}/etc/tls/cert.pem")

        relocator.relocate(root, listOf(cacert))

        assertEquals("$newFiles/usr/etc/tls/cert.pem", Files.readSymbolicLink(path).toString())
    }

    @Test
    fun `a link to the Termux folder itself is relocated`() {
        val path = link("home-link", ToolchainLayout.TERMUX_FILES)

        relocator.relocate(root, listOf("home-link"))

        assertEquals(newFiles, Files.readSymbolicLink(path).toString())
    }

    @Test
    fun `relative links and links elsewhere are left alone`() {
        val relative = link("bin/clang", "clang-19")
        val system = link("bin/sh", "/system/bin/sh")
        // Same characters at the start, but another folder.
        val lookalike = link("bin/other", "${ToolchainLayout.TERMUX_FILES}-other/usr/bin/x")

        relocator.relocate(root, listOf("bin/clang", "bin/sh", "bin/other"))

        assertEquals("clang-19", Files.readSymbolicLink(relative).toString())
        assertEquals("/system/bin/sh", Files.readSymbolicLink(system).toString())
        assertEquals("${ToolchainLayout.TERMUX_FILES}-other/usr/bin/x", Files.readSymbolicLink(lookalike).toString())
    }
}
