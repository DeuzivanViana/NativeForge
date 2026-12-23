package io.nativeforge.core.common.text

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class IndentTest {
    private val two = Indent(2)
    private val four = Indent(4)
    private val tabs = Indent(4, tabs = true)

    @Test
    fun oneStepFollowsTheTabWidth() {
        assertEquals("  ", two.unit)
        assertEquals("    ", four.unit)
        assertEquals("\t", tabs.unit)
    }

    @Test
    fun tabKeyGoesToTheNextStop() {
        assertEquals("  ", two.tabAt("", 0))
        assertEquals(" ", two.tabAt("a", 1))
        assertEquals("  ", four.tabAt("ab", 2))
        assertEquals("    ", four.tabAt("\t", 1))
        assertEquals("\t", tabs.tabAt("ab", 2))
    }

    @Test
    fun backspaceInTheIndentationRemovesOneStep() {
        assertEquals(4, four.backspaceLength("        x", 8))
        assertEquals(2, two.backspaceLength("        x", 8))
    }

    @Test
    fun backspaceStopsAtTheTabStopWhenTheIndentationIsUneven() {
        assertEquals(2, four.backspaceLength("      x", 6))
        assertEquals(1, four.backspaceLength("     x", 5))
    }

    @Test
    fun backspaceAfterTextOrTabsRemovesOneCharacter() {
        assertEquals(1, four.backspaceLength("int    x", 7))
        assertEquals(1, four.backspaceLength("\t\tx", 2))
        assertEquals(0, four.backspaceLength("    x", 0))
    }

    @Test
    fun backspaceNeverCrossesATabCharacter() {
        assertEquals(2, four.backspaceLength("\t  x", 3))
        assertEquals(4, four.backspaceLength("\t    x", 5))
    }

    @Test
    fun aFileIndentedWithTabsKeepsThem() {
        assertTrue(Indent.usesTabs(sequenceOf("int main() {", "\treturn 0;", "}")))
        assertFalse(Indent.usesTabs(sequenceOf("int main() {", "    return 0;", "}")))
        assertFalse(Indent.usesTabs(sequenceOf("/*", " * text", " */")))
        assertFalse(Indent.usesTabs(emptySequence()))
    }

    @Test
    fun detectsTheWidthAFileUses() {
        assertEquals(4, Indent.detectWidth(sequenceOf("a {", "    b {", "        c", "    }", "}")))
        assertEquals(2, Indent.detectWidth(sequenceOf("a {", "  b {", "    c", "  }", "}")))
        assertNull(Indent.detectWidth(sequenceOf("a", "b")))
    }

    @Test
    fun commentStarsDoNotCountAsIndentation() {
        assertEquals(4, Indent.detectWidth(sequenceOf("/**", " * one", " * two", " */", "a {", "    b", "}")))
    }

    @Test
    fun reindentChangesOnlyTheIndentation() {
        val text = "void f() {\n    if (x) {\n        g(1,    2);\n    }\n}\n"
        assertEquals("void f() {\n  if (x) {\n    g(1,    2);\n  }\n}\n", convert(text, 2))
    }

    @Test
    fun reindentKeepsAlignmentPastTheLastStep() {
        assertEquals("/*\n * a\n */\nf(\n  a,\n   b)", convert("/*\n * a\n */\nf(\n    a,\n     b)", 2, from = 4))
    }

    @Test
    fun reindentKeepsArgumentsUnderTheirBracket() {
        assertEquals("a {\n  call(x,\n       y);\n  b;\n}", convert("a {\n    call(x,\n         y);\n    b;\n}", 2, from = 4))
        assertEquals("a {\n    call(x,\n         y);\n}", convert("a {\n  call(x,\n       y);\n}", 4, from = 2))
        // Far in, though on a multiple of the step: aligned as well.
        assertEquals("a {\n  longer_call(x,\n              y);\n}", convert("a {\n    longer_call(x,\n                y);\n}", 2, from = 4))
    }

    @Test
    fun reindentKeepsHalfStepLabelsOutOfTheWay() {
        assertEquals("class A {\n  public:\n  int x;\n}", convert("class A {\n  public:\n    int x;\n}", 2, from = 4))
    }

    @Test
    fun reindentWholeText() {
        assertEquals("a {\r\n  b\r\n}\r\n", Indent.reindent("a {\r\n    b\r\n}\r\n", 2))
        assertEquals(null, Indent.reindent("a {\n  b\n}", 2))
        assertEquals(null, Indent.reindent("all:\n\tcc main.c\n", 2))
        assertEquals(null, Indent.reindent("int x;\n", 2))
    }

    @Test
    fun reindentIsReversible() {
        val text = "a {\n    b {\n        c\n    }\n}"
        assertEquals(text, convert(convert(text, 2), 4))
    }

    @Test
    fun reindentToTheSameWidthChangesNothing() {
        assertEquals(emptyList(), Indent.convert("a {\n  b\n}", 2, 2))
    }

    private fun convert(text: String, to: Int, from: Int = Indent.detectWidth(text.lineSequence())!!): String {
        val builder = StringBuilder(text)
        Indent.convert(text, from, to).sortedByDescending { it.offset }
            .forEach { builder.replace(it.offset, it.offset + it.length, " ".repeat(it.spaces)) }
        return builder.toString()
    }

    @Test
    fun snippetsTakeTheTabWidthAndTheLinesIndentation() {
        assertEquals("main() {\n    \n    return 0;\n  }" to 13, two.expand("main() {\n\t¦\n\treturn 0;\n}", "  ").let { it.text to it.caret })
        assertEquals("\\" to 1, four.expand("\\¦", "    ").let { it.text to it.caret })
        assertEquals("|" to 1, four.expand("|¦", "").let { it.text to it.caret })
        assertEquals("abc" to 3, four.expand("abc", "").let { it.text to it.caret })
    }
}
