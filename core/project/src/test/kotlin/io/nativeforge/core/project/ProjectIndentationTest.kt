package io.nativeforge.core.project

import java.io.File
import java.nio.charset.CharacterCodingException
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull

class ProjectIndentationTest {
    private val root = Files.createTempDirectory("nf-indent").toFile()

    @AfterTest fun cleanUp() {
        root.deleteRecursively()
    }

    private fun write(path: String, text: String) = File(root, path).apply {
        parentFile.mkdirs()
        writeText(text)
    }

    @Test
    fun `a project's sources get the width and nothing else changes`() {
        val source = write("src/a.c", FOUR)
        val notes = write("notes.md", FOUR)
        val make = write("Makefile", "all:\n\tcc a.c\n")
        val built = write("build/gen.c", FOUR)

        assertEquals(ProjectIndentation.Conversion(changed = 1, failed = 0), ProjectIndentation.convert(root, 2))

        assertEquals(TWO, source.readText())
        assertEquals(FOUR, notes.readText())
        assertEquals("all:\n\tcc a.c\n", make.readText())
        assertEquals(FOUR, built.readText())
        assertEquals(ProjectIndentation.Conversion(), ProjectIndentation.convert(root, 2))
    }

    @Test
    fun `a file that is not UTF-8 keeps its bytes`() {
        // "é" in Latin-1: decoded leniently and written back, it would become U+FFFD.
        val bytes = "// caf\u00e9\n$FOUR".toByteArray(Charsets.ISO_8859_1)
        val file = File(root, "old.c").apply { writeBytes(bytes) }

        assertFailsWith<CharacterCodingException> { ProjectIndentation.convertFile(file, 2) }
        assertEquals(ProjectIndentation.Conversion(changed = 0, failed = 1), ProjectIndentation.convert(root, 2))
        assertContentEquals(bytes, file.readBytes())
    }

    @Test
    fun `converting a file returns its new text, or null when it already fits`() {
        val file = write("a.c", FOUR)
        assertEquals(TWO, ProjectIndentation.convertFile(file, 2))
        assertNull(ProjectIndentation.convertFile(file, 2))
    }

    @Test
    fun `it can stop between files`() {
        val first = write("a.c", FOUR)
        val second = write("b.c", FOUR)
        var files = 0
        assertFailsWith<InterruptedException> {
            ProjectIndentation.convert(root, 2) { if (++files == 2) throw InterruptedException() }
        }
        assertEquals(TWO, first.readText())
        assertEquals(FOUR, second.readText())
    }

    private companion object {
        const val FOUR = "int main(void) {\n    if (1) {\n        return 0;\n    }\n}\n"
        const val TWO = "int main(void) {\n  if (1) {\n    return 0;\n  }\n}\n"
    }
}
