package io.nativeforge.core.lsp

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class CompletionTriggersTest {

    private fun completes(textWithCaret: String): Boolean {
        val caret = textWithCaret.indexOf('|')
        return CompletionTriggers.shouldComplete(textWithCaret.removeRange(caret, caret + 1), caret)
    }

    @Test
    fun `no completion after the end of a statement or a space (issue 51)`() {
        assertFalse(completes("    int x = 0;|"))
        assertFalse(completes("    printf(\"hi\");|"))
        assertFalse(completes("int main() {|"))
        assertFalse(completes("    foo(a, |"))
        assertFalse(completes("    }|"))
        assertFalse(completes("|"))
        assertFalse(completes("    |"))
    }

    @Test
    fun `completion while a word is typed`() {
        assertTrue(completes("    pri|"))
        assertTrue(completes("    x = my_va|"))
        assertTrue(completes("    _|"))
        assertTrue(completes("    std::vec|tor"))
    }

    @Test
    fun `numbers have nothing to complete`() {
        assertFalse(completes("    x = 10|"))
        assertFalse(completes("    x = 0x1f|"))
        assertFalse(completes("    x = 1.|"))
        assertTrue(completes("    x = v1|"))
    }

    @Test
    fun `member access opens the list`() {
        assertTrue(completes("    point.|"))
        assertTrue(completes("    node->|"))
        assertTrue(completes("    std::|"))
        assertFalse(completes("    a > |"))
        assertFalse(completes("    a >|"))
        assertFalse(completes("    case 1:|"))
    }

    @Test
    fun `include paths open the list`() {
        assertTrue(completes("#include <|"))
        assertTrue(completes("#include \"|"))
        assertTrue(completes("#include <SDL3/|"))
        assertTrue(completes("  #  include <|"))
        assertFalse(completes("#include <stdio.h>|"))
        assertFalse(completes("#include \"game.h\"|"))
        assertFalse(completes("    if (a <|"))
        assertFalse(completes("    puts(\"|"))
    }

    @Test
    fun `word start skips identifier characters only`() {
        assertEquals(4, CompletionTriggers.wordStart("    foo_1", 9))
        assertEquals(5, CompletionTriggers.wordStart("    .", 5))
        assertEquals(0, CompletionTriggers.wordStart("abc", 99))
    }
}
