package io.nativeforge.core.common.text

/**
 * The editor closes brackets and quotes by itself. These rules keep that from getting in the
 * way: the closing one can still be typed, and Backspace takes back both.
 */
object PairTyping {
    private const val OPENERS = "([{"
    private const val CLOSERS = ")]}"

    /** Typing [typed] at [column] of [line] should only move the caret past the same character there. */
    fun typesOver(line: String, column: Int, typed: Char): Boolean {
        if (line.getOrNull(column) != typed) return false
        if (typed == '"' || typed == '\'') return quoteAt(line, column) == typed && !isEscaped(line, column)
        val kind = CLOSERS.indexOf(typed)
        if (kind < 0) return false
        // One more would be too many only when the line has no bracket waiting to be closed.
        var open = 0
        for (i in line.indices) {
            if (line[i] != typed && line[i] != OPENERS[kind] || quoteAt(line, i) != null) continue
            if (line[i] == typed) open-- else open++
        }
        return open <= 0
    }

    /** The caret at [column] sits between the two characters of an empty pair: `(|)`, `"|"`. */
    fun isEmptyPair(line: String, column: Int): Boolean {
        val before = line.getOrNull(column - 1) ?: return false
        val after = line.getOrNull(column) ?: return false
        if (before == '"' || before == '\'') return after == before && quoteAt(line, column) == before
        val kind = OPENERS.indexOf(before)
        return kind >= 0 && after == CLOSERS[kind]
    }

    /** The quote of the string or character literal that [column] is inside of, or null. */
    private fun quoteAt(line: String, column: Int): Char? {
        var quote: Char? = null
        for (i in 0 until column) {
            val c = line[i]
            when {
                isEscaped(line, i) -> Unit
                quote == null && (c == '"' || c == '\'') -> quote = c
                c == quote -> quote = null
            }
        }
        return quote
    }

    private fun isEscaped(line: String, column: Int): Boolean {
        var slashes = 0
        while (column - 1 - slashes >= 0 && line[column - 1 - slashes] == '\\') slashes++
        return slashes % 2 == 1
    }
}
