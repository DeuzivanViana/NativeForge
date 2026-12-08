package io.nativeforge.core.project.tree

import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ProjectFilesTest {

    private val root: File = Files.createTempDirectory("nf-files").toFile()

    @Test
    fun `new entries stay inside the project and out of git`() {
        assertEquals(File(root, "src/a.c"), ProjectFiles.newEntry(root, " /src/a.c "))
        assertNull(ProjectFiles.newEntry(root, ""))
        assertNull(ProjectFiles.newEntry(root, "   "))
        assertNull(ProjectFiles.newEntry(root, "../outside.c"))
        assertNull(ProjectFiles.newEntry(root, "src/../../outside.c"))
        assertNull(ProjectFiles.newEntry(root, ".git/hooks/pre-commit"))
        assertNull(ProjectFiles.newEntry(root, ".git"))
        assertEquals(File(root, ".gitignore"), ProjectFiles.newEntry(root, ".gitignore"))
    }

    @Test
    fun `a link pointing outside the project is detected`() {
        val outside = Files.createTempDirectory("nf-outside").toFile()
        File(outside, "secret.txt").writeText("x")
        Files.createSymbolicLink(File(root, "link").toPath(), outside.toPath())
        File(root, "src").mkdirs()
        File(root, "src/main.c").writeText("")

        assertTrue(ProjectFiles.escapesThroughLink(root, File(root, "link/secret.txt")))
        assertFalse(ProjectFiles.escapesThroughLink(root, File(root, "src/main.c")))
        // Outside the project by path: not a link escape (other checks handle it).
        assertFalse(ProjectFiles.escapesThroughLink(root, File(outside, "secret.txt")))
        assertNull(ProjectFiles.newEntry(root, "link/new.c"))
    }

    @Test
    fun `contains compares paths, not prefixes of names`() {
        assertTrue(ProjectFiles.contains(root, File(root, "src/main.c")))
        assertFalse(ProjectFiles.contains(root, root))
        assertFalse(ProjectFiles.contains(root, File(root.path + "-other", "main.c")))
    }

    @Test
    fun `rename targets are one path segment`() {
        assertTrue(ProjectFiles.isValidName("main.cpp"))
        listOf("", ".", "..", "a/b").forEach { assertFalse(ProjectFiles.isValidName(it), it) }
    }

    @Test
    fun `parents of a relative path`() {
        assertEquals(listOf("a", "a/b"), ProjectFiles.parents("a/b/c"))
        assertEquals(emptyList(), ProjectFiles.parents("a"))
    }

    @Test
    fun `open paths follow a renamed file or folder`() {
        assertEquals("/p/lib", ProjectFiles.remap("/p/src", "/p/src", "/p/lib"))
        assertEquals("/p/lib/a/b.c", ProjectFiles.remap("/p/src/a/b.c", "/p/src", "/p/lib"))
        assertEquals("/p/src2/a.c", ProjectFiles.remap("/p/src2/a.c", "/p/src", "/p/lib"))
        assertTrue(ProjectFiles.isAtOrUnder("/p/src/a.c", "/p/src"))
        assertTrue(ProjectFiles.isAtOrUnder("/p/src", "/p/src"))
        assertFalse(ProjectFiles.isAtOrUnder("/p/src2", "/p/src"))
    }

    @Test
    fun `binary files have a NUL byte near the start`() {
        val text = File(root, "a.c").apply { writeText("int main(void) { return 0; }\n") }
        val binary = File(root, "a.o").apply { writeBytes(byteArrayOf(0x7f, 'E'.code.toByte(), 0, 1)) }
        val empty = File(root, "empty").apply { writeText("") }
        assertFalse(ProjectFiles.looksBinary(text))
        assertTrue(ProjectFiles.looksBinary(binary))
        assertFalse(ProjectFiles.looksBinary(empty))
    }

    @Test
    fun `default file is main, else the first file`() {
        val src = File(root, "src").apply { mkdirs() }
        assertNull(ProjectFiles.defaultSourceFile(src))
        File(src, "util.c").writeText("")
        assertEquals("util.c", ProjectFiles.defaultSourceFile(src)?.name)
        File(src, "game").mkdirs()
        File(src, "game/main.cpp").writeText("")
        assertEquals("main.cpp", ProjectFiles.defaultSourceFile(src)?.name)
    }

    @Test
    fun `default file search does not loop through linked folders`() {
        val src = File(root, "looped").apply { mkdirs() }
        // Two links back to the folder itself: following them is 2^depth paths.
        val linked = runCatching {
            Files.createSymbolicLink(File(src, "a").toPath(), src.toPath())
            Files.createSymbolicLink(File(src, "b").toPath(), src.toPath())
        }.isSuccess
        if (!linked) return
        val started = System.nanoTime()
        assertNull(ProjectFiles.defaultSourceFile(src))
        File(src, "main.c").writeText("")
        assertEquals(File(src, "main.c"), ProjectFiles.defaultSourceFile(src))
        assertTrue(System.nanoTime() - started < 5_000_000_000L)
    }
}
