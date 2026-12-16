package io.nativeforge.core.common.text

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class AnsiTextTest {

    private val esc = "\u001b"

    @Test
    fun `plain text has no spans`() {
        val line = AnsiText.parse("hello world")
        assertEquals("hello world", line.text)
        assertTrue(line.spans.isEmpty())
        assertEquals(AnsiStyle.DEFAULT, line.endStyle)
    }

    @Test
    fun `a basic foreground color covers the text until reset`() {
        val line = AnsiText.parse("a ${esc}[31merror${esc}[0m b")
        assertEquals("a error b", line.text)
        assertEquals(listOf(AnsiSpan(2, 7, AnsiStyle(foreground = AnsiColor.Indexed(1)))), line.spans)
        assertEquals(AnsiStyle.DEFAULT, line.endStyle)
    }

    @Test
    fun `clang style bold and colors combine`() {
        // What clang prints for "main.c:3:5: error: ..." with -fdiagnostics-color=always.
        val raw = "${esc}[1mmain.c:3:5: ${esc}[0m${esc}[0;1;31merror: ${esc}[0m${esc}[1mexpected ';'${esc}[0m"
        val line = AnsiText.parse(raw)
        assertEquals("main.c:3:5: error: expected ';'", line.text)
        assertEquals(
            listOf(
                AnsiSpan(0, 12, AnsiStyle(bold = true)),
                AnsiSpan(12, 19, AnsiStyle(foreground = AnsiColor.Indexed(1), bold = true)),
                AnsiSpan(19, 31, AnsiStyle(bold = true)),
            ),
            line.spans,
        )
    }

    @Test
    fun `bright, 256 and true colors`() {
        val line = AnsiText.parse("${esc}[92mA${esc}[38;5;208mB${esc}[38;2;1;2;3mC${esc}[48;5;17mD${esc}[39;49mE")
        assertEquals("ABCDE", line.text)
        assertEquals(
            listOf(
                AnsiSpan(0, 1, AnsiStyle(foreground = AnsiColor.Indexed(10))),
                AnsiSpan(1, 2, AnsiStyle(foreground = AnsiColor.Indexed(208))),
                AnsiSpan(2, 3, AnsiStyle(foreground = AnsiColor.Rgb(0x010203))),
                AnsiSpan(3, 4, AnsiStyle(foreground = AnsiColor.Rgb(0x010203), background = AnsiColor.Indexed(17))),
            ),
            line.spans,
        )
    }

    @Test
    fun `colon separated extended colors are understood`() {
        val line = AnsiText.parse("${esc}[38:5:196mX")
        assertEquals(listOf(AnsiSpan(0, 1, AnsiStyle(foreground = AnsiColor.Indexed(196)))), line.spans)
    }

    @Test
    fun `attributes switch on and off`() {
        val line = AnsiText.parse("${esc}[1;3;4;7ma${esc}[22;23;24;27mb${esc}[2mc${esc}[22md")
        assertEquals("abcd", line.text)
        assertEquals(
            listOf(
                AnsiSpan(0, 1, AnsiStyle(bold = true, italic = true, underline = true, inverse = true)),
                AnsiSpan(2, 3, AnsiStyle(faint = true)),
            ),
            line.spans,
        )
    }

    @Test
    fun `empty parameters mean reset`() {
        val line = AnsiText.parse("${esc}[31ma${esc}[mb")
        assertEquals(listOf(AnsiSpan(0, 1, AnsiStyle(foreground = AnsiColor.Indexed(1)))), line.spans)
    }

    @Test
    fun `the style carries over to the next line`() {
        val first = AnsiText.parse("${esc}[33mwarning")
        assertEquals(AnsiStyle(foreground = AnsiColor.Indexed(3)), first.endStyle)
        val second = AnsiText.parse("still yellow${esc}[0m", first.endStyle)
        assertEquals(listOf(AnsiSpan(0, 12, AnsiStyle(foreground = AnsiColor.Indexed(3)))), second.spans)
        assertEquals(AnsiStyle.DEFAULT, second.endStyle)
    }

    @Test
    fun `other control sequences are removed without effect`() {
        // Erase line, cursor moves, an OSC 8 hyperlink (gcc), a title, a charset switch.
        val raw = "${esc}[2K${esc}[1Gstart ${esc}]8;;file:///a.c\u0007a.c${esc}]8;;\u0007 ${esc}]0;title${esc}\\end${esc}(B"
        val line = AnsiText.parse(raw)
        assertEquals("start a.c end", line.text)
        assertTrue(line.spans.isEmpty())
    }

    @Test
    fun `a cut off sequence at the end is dropped`() {
        assertEquals("abc", AnsiText.parse("abc${esc}[1;3").text)
        assertEquals("abc", AnsiText.parse("abc$esc").text)
        assertEquals("abc", AnsiText.parse("abc${esc}]8;;x").text)
    }

    @Test
    fun `unknown and out of range codes are ignored`() {
        val line = AnsiText.parse("${esc}[38;5;999;58;5;3;31ma${esc}[38;2;300mb")
        assertEquals("ab", line.text)
        assertEquals(
            listOf(AnsiSpan(0, 2, AnsiStyle(foreground = AnsiColor.Indexed(1)))),
            line.spans,
        )
    }

    @Test
    fun `strip removes every escape sequence`() {
        assertEquals("main.c:3:5: error: x", AnsiText.strip("${esc}[1mmain.c:3:5: ${esc}[0;1;31merror: ${esc}[0mx"))
        assertEquals("plain", AnsiText.strip("plain"))
    }

    @Test
    fun `strip returns the same instance when there is nothing to remove`() {
        val text = "no escapes here"
        assertTrue(AnsiText.strip(text) === text)
    }

    @Test
    fun `clip keeps spans inside the first characters`() {
        val line = AnsiText.parse("ab${esc}[31mcdef${esc}[0mgh${esc}[32mij")
        val clipped = line.clip(5)
        assertEquals("abcde", clipped.text)
        assertEquals(listOf(AnsiSpan(2, 5, AnsiStyle(foreground = AnsiColor.Indexed(1)))), clipped.spans)
    }
}
