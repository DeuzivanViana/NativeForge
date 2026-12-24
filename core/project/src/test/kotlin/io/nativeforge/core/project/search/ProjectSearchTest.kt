package io.nativeforge.core.project.search

import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class ProjectSearchTest {

    private val root: File = Files.createTempDirectory("nf-search").toFile()

    private fun file(path: String, text: String) = File(root, path).apply { parentFile.mkdirs(); writeText(text) }

    @Test
    fun `finds matches with 1-based line and column and a preview`() {
        file("src/main.cpp", "int main() {\n    int count = 0;\n    return count;\n}\n")
        val result = ProjectSearch.search(root, SearchQuery("count"))
        assertEquals(2, result.totalMatches)
        val matches = result.files.single().matches
        assertEquals("src/main.cpp", result.files.single().relativePath)
        assertEquals(listOf(2 to 9, 3 to 12), matches.map { it.line to it.column })
        val first = matches.first()
        assertEquals("int count = 0;", first.preview)
        assertEquals("count", first.preview.substring(first.previewStart, first.previewEnd))
    }

    @Test
    fun `case, whole word and regex options`() {
        val text = "Count count counter COUNT"
        fun count(query: SearchQuery) = ProjectSearch.find(text, ProjectSearch.compile(query).getOrThrow()!!).size
        assertEquals(4, count(SearchQuery("count")))
        assertEquals(2, count(SearchQuery("count", matchCase = true)))
        assertEquals(3, count(SearchQuery("count", wholeWord = true)))
        assertEquals(1, count(SearchQuery("count", matchCase = true, wholeWord = true)))
        assertEquals(1, count(SearchQuery("c[a-z]+er", regex = true, matchCase = true)))
        // Without regex mode, regex characters are literal.
        assertEquals(0, count(SearchQuery("c.unt", matchCase = true)))
    }

    @Test
    fun `invalid regex is reported`() {
        assertTrue(ProjectSearch.compile(SearchQuery("(", regex = true)).isFailure)
    }

    @Test
    fun `skips build output, git, binaries and uses unsaved editor text`() {
        file("main.c", "needle on disk")
        file("build/out.c", "needle")
        file(".git/config", "needle")
        File(root, "lib.bin").writeBytes(byteArrayOf(0, 'n'.code.toByte(), 'e'.code.toByte()) + "needle".toByteArray())
        file("src/build/kept.c", "needle")
        val result = ProjectSearch.search(root, SearchQuery("needle"), textOf = { if (it.name == "main.c") "no match here" else null })
        assertEquals(listOf("src/build/kept.c"), result.files.map { it.relativePath })
    }

    @Test
    fun `stops at the match limit`() {
        file("a.txt", "x\n".repeat(10))
        file("b.txt", "x\n".repeat(10))
        val result = ProjectSearch.search(root, SearchQuery("x"), maxMatches = 15)
        assertEquals(15, result.totalMatches)
        assertTrue(result.truncated)
    }

    @Test
    fun `literal and regex replacement`() {
        assertEquals("b $1 b" to 2, ProjectSearch.replace("a $1 a", SearchQuery("a", wholeWord = true), "b"))
        assertEquals("x $1" to 1, ProjectSearch.replace("a $1", SearchQuery("a", wholeWord = true), "x"))
        assertEquals(
            "setY(getX()); setW(getV());" to 2,
            ProjectSearch.replace("setX(getY()); setV(getW());", SearchQuery("set(\\w)\\(get(\\w)", regex = true), "set$2(get$1"),
        )
        assertEquals("a\$b" to 1, ProjectSearch.replace("ab", SearchQuery("ab", regex = true), "a\\\$b"))
        val edits = ProjectSearch.replacements("one two one", SearchQuery("one"), "1")
        assertEquals(listOf(Triple(0, 3, "1"), Triple(8, 3, "1")), edits)
    }

    @Test
    fun `long lines are shortened around the hit`() {
        val line = "a".repeat(300) + "needle" + "b".repeat(300)
        val match = ProjectSearch.find(line, ProjectSearch.compile(SearchQuery("needle")).getOrThrow()!!).single()
        assertTrue(match.preview.startsWith("…") && match.preview.endsWith("…"))
        assertEquals("needle", match.preview.substring(match.previewStart, match.previewEnd))
        assertEquals(301, match.column)
    }

    @Test
    fun `a runaway regex stops when the search is cancelled`() {
        // Backtracks for far longer than anyone waits on a line of a's that does not end the pattern.
        val regex = ProjectSearch.compile(SearchQuery("(.*a){20}$", regex = true)).getOrThrow()!!
        val text = "a".repeat(60) + "!"
        var checks = 0
        val started = System.nanoTime()
        kotlin.test.assertFailsWith<IllegalStateException> {
            ProjectSearch.find(text, regex, checkCancelled = { if (++checks > 3) error("cancelled") })
        }
        assertTrue(System.nanoTime() - started < 5_000_000_000L, "the regex was stopped, not run to the end")
    }

    @Test
    fun `a match at a known line and column gets the same preview as a search hit`() {
        val text = "int main() {\r\n    int count = 0;\r\n    return count;\n}"
        val match = ProjectSearch.matchAt(text, line = 1, column = 8, length = 5)!!
        assertEquals(2 to 9, match.line to match.column)
        assertEquals("int count = 0;", match.preview)
        assertEquals("count", match.preview.substring(match.previewStart, match.previewEnd))
        assertEquals("count", text.substring(match.start, match.end))
    }

    @Test
    fun `a match past the end of its line or file is clamped or dropped`() {
        val text = "ab\ncd"
        val clamped = ProjectSearch.matchAt(text, line = 0, column = 1, length = 10)!!
        assertEquals("b", text.substring(clamped.start, clamped.end))
        assertEquals(null, ProjectSearch.matchAt(text, line = 5, column = 0, length = 1))
        assertEquals(null, ProjectSearch.matchAt(text, line = -1, column = 0, length = 1))
    }

    @Test
    fun `a match that runs to the end of its line does not overflow`() {
        // Find references passes Int.MAX_VALUE for a range that spans lines.
        val text = "int x;\n    long_name(a,\n      b);"
        val match = ProjectSearch.matchAt(text, line = 1, column = 4, length = Int.MAX_VALUE)!!
        assertEquals("long_name(a,", text.substring(match.start, match.end))
        assertEquals("long_name(a,", match.preview.substring(match.previewStart, match.previewEnd))
    }

    @Test
    fun `a replacement that never ends can be stopped`() {
        var checks = 0
        kotlin.test.assertFailsWith<IllegalStateException> {
            ProjectSearch.replace("a".repeat(200) + "!", SearchQuery("(.*a){20}$", regex = true), "x") { if (++checks > 3) error("cancelled") }
        }
    }
}
