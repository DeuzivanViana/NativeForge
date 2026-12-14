package io.nativeforge.core.lsp

/**
 * Decides when the editor asks the language server for completions while the user types.
 *
 * The editor asks after every typed character. clangd answers a request with an empty word
 * (after `;`, `)`, `}` or a space) with every symbol in scope, and Enter would then accept the
 * first of them (issue #51). So completion runs only while a word is being typed, after a
 * member access (`.`, `->`, `::`) and inside `#include <...>` / `"..."`; Ctrl+Space still asks
 * anywhere.
 */
object CompletionTriggers {

    fun isIdentifierPart(c: Char): Boolean = c.isLetterOrDigit() || c == '_'

    /** Column where the word that ends at [column] in [line] starts ([column] when there is none). */
    fun wordStart(line: CharSequence, column: Int): Int {
        var start = column.coerceIn(0, line.length)
        while (start > 0 && isIdentifierPart(line[start - 1])) start--
        return start
    }

    /** True when typing at [column] in [line] should ask the server for completions. */
    fun shouldComplete(line: CharSequence, column: Int): Boolean {
        val caret = column.coerceIn(0, line.length)
        val start = wordStart(line, caret)
        if (start < caret) {
            // A word being typed; not a number (`10`, `0x1f`), which has nothing to complete.
            return !line[start].isDigit()
        }
        return isMemberAccess(line, caret) || isIncludePath(line, caret)
    }

    /** `.` (not the dot of `1.5`), `->` or `::` right before [column]. */
    fun isMemberAccess(line: CharSequence, column: Int): Boolean {
        val caret = column.coerceIn(0, line.length)
        if (caret == 0) return false
        val previous = if (caret >= 2) line[caret - 2] else ' '
        return when (line[caret - 1]) {
            '.' -> !previous.isDigit()
            '>' -> previous == '-'
            ':' -> previous == ':'
            else -> false
        }
    }

    /**
     * True when [inserted] (just typed or inserted by a toolbar key, ending at [column] of
     * [line]) completes a member access: `.`, `->` or `::`. Not for pasted lines or for text that
     * only ends after the trigger.
     */
    fun opensMemberCompletion(inserted: CharSequence, line: CharSequence, column: Int): Boolean {
        if (inserted.isEmpty() || inserted.last() !in ".>:" || inserted.any { it == '\n' || it == '\r' }) return false
        return isMemberAccess(line, column)
    }

    /**
     * True when the caret at [column] of [line] just entered a call's argument list: right after
     * its `(`, or after a `,` between its arguments (spaces after either are fine). Not for
     * control statements (`if (`), grouping parentheses, strings or comments.
     */
    fun opensSignatureHelp(line: CharSequence, column: Int): Boolean {
        val caret = column.coerceIn(0, line.length)
        val open = ArrayList<Int>()
        var quote: Char? = null
        var i = 0
        while (i < caret) {
            val c = line[i]
            when {
                quote != null -> when (c) {
                    '\\' -> i++
                    quote -> quote = null
                }
                c == '"' || c == '\'' -> quote = c
                c == '/' && i + 1 < caret && line[i + 1] == '/' -> return false
                c == '(' -> open += i
                c == ')' -> if (open.isNotEmpty()) open.removeAt(open.lastIndex)
            }
            i++
        }
        if (quote != null || open.isEmpty()) return false
        var last = caret - 1
        while (last >= 0 && line[last].isWhitespace()) last--
        if (last < 0) return false
        return when (line[last]) {
            '(' -> last == open.last() && isCall(line, last)
            ',' -> isCall(line, open.last())
            else -> false
        }
    }

    /** The `(` at [paren] follows a function name (not a keyword such as `if` or `while`). */
    private fun isCall(line: CharSequence, paren: Int): Boolean {
        var end = paren
        while (end > 0 && line[end - 1].isWhitespace()) end--
        val start = wordStart(line, end)
        if (start == end || line[start].isDigit()) return false
        return line.subSequence(start, end).toString() !in NOT_CALLS
    }

    private val NOT_CALLS = setOf(
        "if", "while", "for", "switch", "return", "catch", "sizeof", "alignof", "decltype", "typeof",
        "defined", "__attribute__", "static_assert", "_Static_assert", "noexcept", "alignas",
    )

    /** Right after `<`, `"` or `/` in the path of an `#include` (or `#import`) line. */
    fun isIncludePath(line: CharSequence, column: Int): Boolean {
        val caret = column.coerceIn(0, line.length)
        if (caret == 0 || line[caret - 1] !in "<\"/") return false
        val directive = INCLUDE.find(line.subSequence(0, caret)) ?: return false
        // The path is still open: no closing `>` or second `"` before the caret.
        val path = line.subSequence(directive.range.last + 1, caret)
        return path.none { it == '>' } && path.count { it == '"' } <= 1
    }

    private val INCLUDE = Regex("""^\s*#\s*(include|include_next|import)\s*(?=[<"])""")
}
