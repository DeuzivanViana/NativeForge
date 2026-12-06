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
