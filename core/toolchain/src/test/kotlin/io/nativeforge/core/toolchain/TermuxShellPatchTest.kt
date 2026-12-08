package io.nativeforge.core.toolchain

import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class TermuxShellPatchTest {

    private val termuxSh = "/data/data/com.termux/files/usr/bin/sh"
    private val termuxBashrc = "/data/data/com.termux/files/usr/etc/bash.bashrc"

    private fun elf(vararg strings: String): ByteArray {
        val body = strings.joinToString("") { it + "\u0000" }.toByteArray(Charsets.US_ASCII)
        return byteArrayOf(0x7F, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), 2, 1, 1, 0) + body
    }

    @Test
    fun `the shell path becomes system sh with the same length and tail`() {
        val replacement = TermuxShellPatch.replacement
        assertEquals(termuxSh.length, replacement.length)
        assertTrue(replacement.endsWith("/bin/sh"))
        assertEquals("/system/bin/sh", replacement.replace(Regex("/+"), "/"))
    }

    @Test
    fun `ninja make and cmake strings are patched but longer paths are not`() {
        val bytes = elf(termuxSh, "SHELL = $termuxSh\n\n", "$termuxSh-wrapper", "${termuxSh}a256sum", "/bin/sh")
        assertEquals(2, TermuxShellPatch.patch(bytes))
        val text = bytes.decodeToString()
        assertFalse("$termuxSh\u0000" in text || "$termuxSh\n" in text)
        assertTrue("SHELL = ${TermuxShellPatch.replacement}\n" in text)
        assertTrue("$termuxSh-wrapper" in text && "${termuxSh}a256sum" in text)
    }

    @Test
    fun `binaries in the prefix are patched once and remembered`() {
        val root = Files.createTempDirectory("nf-shpatch").toFile()
        val bin = File(root, "bin").apply { mkdirs() }
        val ninja = File(bin, "ninja").apply { writeBytes(elf(termuxSh)); setExecutable(true) }
        File(bin, "script").writeText("#!$termuxSh\n")
        val stamp = File(root, "stamp.txt")

        assertEquals(listOf("ninja"), TermuxShellPatch.patchDirectory(bin, stamp))
        assertTrue(ninja.canExecute())
        assertTrue(TermuxShellPatch.replacement in ninja.readBytes().decodeToString())
        assertTrue("#!$termuxSh" in File(bin, "script").readText(), "text files are the relocator's job")
        assertEquals(emptyList(), TermuxShellPatch.patchDirectory(bin, stamp))
    }

    @Test
    fun `bash's system-wide bashrc points at a missing file with the same length and tail`() {
        val replacement = TermuxShellPatch.bashrcReplacement
        assertEquals(termuxBashrc.length, replacement.length)
        assertTrue(replacement.endsWith("/bash.bashrc"))
        assertEquals("/nativeforge-no-global-rc/bash.bashrc", replacement.replace(Regex("/+"), "/"))
        assertFalse("com.termux" in replacement)

        val bytes = elf("~/.bashrc", termuxBashrc, "$termuxBashrc.d", termuxSh)
        assertEquals(2, TermuxShellPatch.patch(bytes))
        val text = bytes.decodeToString()
        assertTrue("\u0000$replacement\u0000" in text)
        assertTrue("~/.bashrc\u0000" in text && "$termuxBashrc.d" in text)
        assertTrue(TermuxShellPatch.replacement in text)
    }

    @Test
    fun `binaries checked by an older patch version are read again`() {
        val root = Files.createTempDirectory("nf-shpatch").toFile()
        val bash = File(root, "bash").apply { writeBytes(elf(termuxBashrc)); setExecutable(true) }
        // Stamp written before the bashrc rewrite existed: no header, bash already listed.
        val stamp = File(root, "stamp.txt").apply { writeText("bash\t${bash.length()}\t${bash.lastModified()}\n") }

        assertEquals(listOf("bash"), TermuxShellPatch.patchFiles(listOf(bash), stamp))
        assertTrue(TermuxShellPatch.bashrcReplacement in bash.readBytes().decodeToString())
        assertTrue(bash.canExecute())
        assertEquals(emptyList(), TermuxShellPatch.patchFiles(listOf(bash), stamp))
    }
}
