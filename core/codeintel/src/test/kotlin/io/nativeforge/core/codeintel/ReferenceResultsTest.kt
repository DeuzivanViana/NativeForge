package io.nativeforge.core.codeintel

import io.nativeforge.core.lsp.DocumentUri
import io.nativeforge.core.lsp.Location
import io.nativeforge.core.lsp.Position
import io.nativeforge.core.lsp.Range
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class ReferenceResultsTest {

    private val root: File = Files.createTempDirectory("nf-refs").toFile()

    private fun file(path: String, text: String) = File(root, path).apply { parentFile.mkdirs(); writeText(text) }

    private fun at(file: File, line: Int, character: Int, length: Int) =
        Location(DocumentUri.of(file), Range(Position(line, character), Position(line, character + length)))

    @Test
    fun `references are grouped by file in path order and sorted by position`() {
        val main = file("src/main.c", "#include \"game.h\"\nint main(void) {\n    score = 1;\n    return score;\n}\n")
        val header = file("include/game.h", "extern int score;\n")
        val refs = listOf(at(main, 3, 11, 5), at(header, 0, 11, 5), at(main, 2, 4, 5))

        val result = ReferenceResults.build(refs, root)

        assertEquals(listOf("include/game.h", "src/main.c"), result.files.map { it.relativePath })
        assertEquals(3, result.totalMatches)
        val inMain = result.files[1].matches
        assertEquals(listOf(3 to 5, 4 to 12), inMain.map { it.line to it.column })
        assertEquals("score = 1;", inMain[0].preview)
        assertEquals("score", inMain[0].preview.substring(inMain[0].previewStart, inMain[0].previewEnd))
    }

    @Test
    fun `unsaved editor text is used instead of the file on disk`() {
        val main = file("main.c", "int old;\n")
        val result = ReferenceResults.build(listOf(at(main, 0, 4, 3)), root, textOf = { if (it == main) "int new;\n" else null })
        assertEquals("int new;", result.files.single().matches.single().preview)
    }

    @Test
    fun `references outside the project and duplicates are left out`() {
        val main = file("main.c", "int x;\n")
        val outside = Files.createTempFile("nf-system", ".h").toFile().apply { writeText("int x;\n") }
        val result = ReferenceResults.build(listOf(at(main, 0, 4, 1), at(main, 0, 4, 1), at(outside, 0, 4, 1)), root)
        assertEquals(1, result.totalMatches)
        assertEquals(1, result.outside)
    }

    @Test
    fun `a file that cannot be read is skipped`() {
        val missing = File(root, "gone.c")
        val result = ReferenceResults.build(listOf(at(missing, 0, 0, 1)), root)
        assertTrue(result.files.isEmpty())
    }
}
