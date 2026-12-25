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
    fun `a file that is not UTF-8 keeps its bytes`() {
        // "é" in Latin-1: decoded leniently and written back, it would become U+FFFD.
        val bytes = "// caf\u00e9\n$FOUR".toByteArray(Charsets.ISO_8859_1)
        val file = File(root, "old.c").apply { writeBytes(bytes) }

        assertFailsWith<CharacterCodingException> { ProjectIndentation.convertFile(file, 2) }
        assertContentEquals(bytes, file.readBytes())
    }

    @Test
    fun `converting a file returns its new text, or null when it already fits`() {
        val file = write("a.c", FOUR)
        assertEquals(TWO, ProjectIndentation.convertFile(file, 2))
        assertNull(ProjectIndentation.convertFile(file, 2))
    }

    private companion object {
        const val FOUR = "int main(void) {\n    if (1) {\n        return 0;\n    }\n}\n"
        const val TWO = "int main(void) {\n  if (1) {\n    return 0;\n  }\n}\n"
    }
}
