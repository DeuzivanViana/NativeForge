package io.nativeforge.core.common.text

import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** `|` is the caret. */
class PairTypingTest {
    private fun over(text: String, typed: Char) = PairTyping.typesOver(text.replace("|", ""), text.indexOf('|'), typed)
    private fun empty(text: String) = PairTyping.isEmptyPair(text.replace("|", ""), text.indexOf('|'))

    @Test
    fun closingBracketsGoOverTheOnesAlreadyThere() {
        assertTrue(over("main(|)", ')'))
        assertTrue(over("a[0|]", ']'))
        assertTrue(over("f(g(x|))", ')'))
        assertTrue(over("std::vector<int> v{1|};", '}'))
    }

    @Test
    fun aMissingBracketIsTyped() {
        assertFalse(over("f(g(x|)", ')'))
        assertFalse(over("f(x|", ')'))
        assertFalse(over("f(x|]", ')'))
    }

    @Test
    fun bracketsInTextDoNotCount() {
        assertTrue(over("puts(\"(\"|)", ')'))
    }

    @Test
    fun theClosingQuoteIsTypedOver() {
        assertTrue(over("puts(\"hi|\")", '"'))
        assertTrue(over("puts(\"|\")", '"'))
        assertTrue(over("c = 'x|';", '\''))
    }

    @Test
    fun anOpeningOrEscapedQuoteIsTyped() {
        assertFalse(over("puts(|\"hi\")", '"'))
        assertFalse(over("puts(\"a\\|\")", '"'))
        assertFalse(over("puts(|)", '"'))
    }

    @Test
    fun otherCharactersAreTyped() {
        assertFalse(over("a|;", ';'))
        assertFalse(over("(|(", '('))
    }

    @Test
    fun backspaceInAnEmptyPairTakesBoth() {
        assertTrue(empty("f(|)"))
        assertTrue(empty("s = \"|\""))
        assertFalse(empty("f(|x)"))
        assertFalse(empty("(|"))
        assertFalse(empty("|)"))
        // The first quote closes a string and the second opens another one.
        assertFalse(empty("\"a\"|\"b\""))
    }
}
