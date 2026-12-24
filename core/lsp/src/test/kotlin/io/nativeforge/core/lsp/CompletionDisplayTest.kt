package io.nativeforge.core.lsp

import org.junit.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class CompletionDisplayTest {
    private fun item(label: String, filter: String? = null, detail: String? = null, extra: List<String> = emptyList()) = CompletionItem(
        label = label, kind = CompletionKind.FUNCTION, detail = detail, documentation = null, sortText = null,
        filterText = filter, textEdit = null, insertText = null,
        additionalTextEdits = extra.map { TextEdit(Range(Position(0, 0), Position(0, 0)), it) },
    )

    @Test
    fun `a function splits into name, parameters and type`() {
        val shown = CompletionDisplay.of(item("DrawText(const char *text, int x)", "DrawText", "void"))
        assertEquals(CompletionDisplay("DrawText", "(const char *text, int x)", "void", null), shown)
    }

    @Test
    fun `without a filter text the name ends at the first bracket`() {
        assertEquals("(int)", CompletionDisplay.of(item("puts(int)")).signature)
        assertEquals("<class T>", CompletionDisplay.of(item("vector<class T>")).signature)
        assertEquals(CompletionDisplay("count", "", null, null), CompletionDisplay.of(item("count")))
    }

    @Test
    fun `operators and qualified names stay whole`() {
        assertEquals("operator()", CompletionDisplay.of(item("operator()(int a)", "operator()")).name)
        assertEquals("std::sort", CompletionDisplay.of(item("std::sort(It a, It b)", "sort")).name)
    }

    @Test
    fun `clangd's insertion mark is not part of the name and the header is given`() {
        val shown = CompletionDisplay.of(item("•printf(const char *format, ...)", "printf", "int", listOf("#include <stdio.h>\n")))
        assertEquals("printf", shown.name)
        assertEquals("<stdio.h>", shown.addsInclude)
        assertEquals("\"my.h\"", CompletionDisplay.of(item("f()", "f", null, listOf("#include \"my.h\"\n"))).addsInclude)
        assertNull(CompletionDisplay.of(item("f()", "f", null, listOf("using x;"))).addsInclude)
    }

    @Test
    fun `overload count loses its brackets and only the first line of the detail is kept`() {
        assertEquals("3 overloads", CompletionDisplay.of(item("f(…)", "f", "[3 overloads]")).type)
        assertEquals("int", CompletionDisplay.of(item("f()", "f", "int\n<a.h>")).type)
        assertNull(CompletionDisplay.of(item("f()", "f", "  ")).type)
    }

    @Test
    fun `matched letters prefer the start, then a run, then scattered letters`() {
        assertEquals(listOf(0..4), CompletionDisplay.matches("DrawText", "drawt"))
        assertEquals(listOf(4..7), CompletionDisplay.matches("DrawText", "text"))
        assertEquals(listOf(0..0, 4..5), CompletionDisplay.matches("DrawText", "dte"))
        assertEquals(emptyList(), CompletionDisplay.matches("DrawText", "xyz"))
        assertEquals(emptyList(), CompletionDisplay.matches("DrawText", ""))
    }
}
