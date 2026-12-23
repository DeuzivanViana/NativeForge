package io.nativeforge.core.common.text

/** What a language indents, besides the lines inside brackets. */
enum class IndentRules {
    /** C, C++ and languages with their blocks: access specifiers, `case` labels, `if` without braces. */
    C_LIKE,

    /** Only what is inside brackets (JSON, CMake, TOML...). */
    BRACKETS,

    /** Blocks after a `:`. */
    PYTHON,

    /** Recipes after a `target:` line. */
    MAKE,
}

/** What Enter inserts; the caret goes [caretBack] characters before its end. */
data class NewLine(val text: String, val caretBack: Int = 0)

/**
 * Indentation while typing: of the line that Enter starts ([newLine]) and of a line whose first
 * word turned out to belong elsewhere, such as `public:` or `}` ([typed]).
 *
 * It reads lines, not a syntax tree, so it also works in code that does not compile yet.
 */
class SmartIndent(private val rules: IndentRules, private val indent: Indent) {

    /** What Enter inserts at [column] of [line]. */
    fun newLine(lineAt: (Int) -> String, line: Int, column: Int): NewLine {
        val text = lineAt(line)
        val before = text.substring(0, column)
        val base = before.leadingBlank()
        if (before.isBlank() || before.isCommentBody()) return NewLine("\n$base")
        val code = code(before)
        val after = text.substring(column).trimStart()
        if (rules == IndentRules.MAKE) {
            return NewLine(if (MAKE_RULE.matches(code)) "\n\t" else "\n$base")
        }

        val opener = lastOpener(code)
        if (opener >= 0) {
            val closes = after.firstOrNull() == closerOf(code[opener])
            return when {
                closes && opener == code.lastIndex -> NewLine("\n$base${indent.unit}\n$base", caretBack = base.length + 1)
                closes && code[opener] == '{' -> NewLine("\n$base")
                else -> NewLine("\n$base${indent.unit}")
            }
        }
        return NewLine("\n" + when (rules) {
            IndentRules.C_LIKE -> afterStatement(lineAt, line, code, base, closesBlock = after.startsWith('}'))
            IndentRules.PYTHON -> when {
                code.endsWith(':') -> base + indent.unit
                PYTHON_BLOCK_END.containsMatchIn(code) -> outdent(base)
                else -> base
            }
            else -> if (after.startsWith('}')) outdent(base) else base
        })
    }

    private fun afterStatement(lineAt: (Int) -> String, line: Int, code: String, base: String, closesBlock: Boolean): String = when {
        // To the next step, not one step further: some styles write `public:` half a step in.
        ACCESS.isLabel(code) || CASE.isLabel(code) -> indent.of((indent.columns(base) / indent.width + 1) * indent.width)
        isBraceless(code) -> base + indent.unit
        closesBlock -> outdent(base)
        code.endsWith(';') || code.endsWith('}') -> afterBody(lineAt, line, base)
        else -> base
    }

    /** The statement on [line] may be the whole body of an `if`, `for`...: the next one lines up with that. */
    private fun afterBody(lineAt: (Int) -> String, line: Int, base: String): String {
        var result = base
        var at = previousLine(lineAt, line)
        while (at >= 0) {
            val text = lineAt(at)
            val blank = text.leadingBlank()
            if (!isBraceless(code(text)) || indent.columns(blank) >= indent.columns(result)) break
            result = blank
            at = previousLine(lineAt, at)
        }
        return result
    }

    /**
     * The indentation [line] should have once the text before [column] was typed, or null to
     * leave it: `}` lines up with its block, `public:` with its class, `case` with the one above
     * and `{` with its `if`.
     */
    fun typed(lineAt: (Int) -> String, line: Int, column: Int): String? {
        if (rules != IndentRules.C_LIKE) return null
        val text = lineAt(line)
        val code = code(text.substring(0, column)).trim()
        val wanted = when {
            code == "}" -> enclosing(lineAt, line)?.takeIf { it.opener == '{' }?.indent
            code == "{" -> previousLine(lineAt, line).takeIf { it >= 0 }?.let(lineAt)
                ?.takeIf { isBraceless(code(it)) }?.leadingBlank()
            ACCESS.isLabel(code) -> enclosing(lineAt, line, ACCESS)?.takeIf { it.opener != '(' && it.opener != '[' }?.indent
            // The first case stays where it was typed: styles differ, and the next ones follow it.
            CASE.isLabel(code) -> enclosing(lineAt, line, CASE)?.takeIf { it.opener == null }?.indent
            else -> null
        }
        return wanted.takeIf { it != text.leadingBlank() }
    }

    /** [opener] is the bracket around a line, or null when a label on the same level came first. */
    private class Enclosing(val indent: String, val opener: Char?)

    /** Looks up from [line] for the bracket it is in, or for a line of that same block that is a [label]. */
    private fun enclosing(lineAt: (Int) -> String, line: Int, label: Regex? = null): Enclosing? {
        var depth = 0
        for (at in line - 1 downTo maxOf(0, line - MAX_LINES_UP)) {
            val text = lineAt(at)
            if (text.isBlank() || text.isCommentBody()) continue
            val code = code(text)
            for (i in code.indices.reversed()) {
                when (code[i]) {
                    '}', ')', ']' -> depth++
                    '{', '(', '[' -> if (depth == 0) return Enclosing(text.leadingBlank(), code[i]) else depth--
                }
            }
            if (depth == 0 && label != null && label.find(code) != null) return Enclosing(text.leadingBlank(), null)
        }
        return null
    }

    private fun previousLine(lineAt: (Int) -> String, line: Int): Int {
        var at = line - 1
        while (at >= 0 && lineAt(at).isBlank()) at--
        return at
    }

    private fun outdent(base: String): String = indent.of((indent.columns(base) - indent.width).coerceAtLeast(0))

    /** Index of the last bracket that [code] opens and does not close, or -1. */
    private fun lastOpener(code: String): Int {
        val open = ArrayList<Int>()
        code.forEachIndexed { i, c ->
            when (c) {
                '{', '(', '[' -> open += i
                '}', ')', ']' -> open.removeLastOrNull()
            }
        }
        return open.lastOrNull() ?: -1
    }

    /** `if (...)`, `else`, `for (...)`, `while (...)` or `do` with its body still to come and no brace. */
    private fun isBraceless(code: String): Boolean {
        if (ELSE_OR_DO.matches(code)) return true
        val open = CONTROL.find(code)?.range?.last ?: return false
        var depth = 0
        for (i in open until code.length) {
            if (code[i] == '(') depth++
            if (code[i] == ')' && --depth == 0) return i == code.lastIndex
        }
        return false
    }

    /** [line] with comments and the insides of string literals blanked, without blanks at the end. */
    private fun code(line: String): String {
        val out = StringBuilder(line)
        val hash = rules == IndentRules.PYTHON || rules == IndentRules.MAKE
        var i = 0
        while (i < line.length) {
            val c = line[i]
            when {
                hash && c == '#' || !hash && line.startsWith("//", i) -> return line.blanked(out, i, line.length)
                !hash && line.startsWith("/*", i) -> {
                    val end = line.indexOf("*/", i + 2).let { if (it < 0) line.length else it + 2 }
                    line.blanked(out, i, end)
                    i = end
                }
                (c == '"' || c == '\'' && !line.isDigitSeparator(i)) && rules != IndentRules.MAKE -> {
                    var end = i + 1
                    while (end < line.length && line[end] != c) end += if (line[end] == '\\') 2 else 1
                    end = end.coerceAtMost(line.length)
                    line.blanked(out, i + 1, end)
                    i = end + 1
                }
                else -> i++
            }
        }
        return out.trimEnd().toString()
    }

    private fun String.blanked(out: StringBuilder, from: Int, to: Int): String {
        for (i in from until to) out.setCharAt(i, ' ')
        return out.trimEnd().toString()
    }

    /** The `'` of `1'000`. */
    private fun String.isDigitSeparator(at: Int): Boolean {
        var start = at
        while (start > 0 && (this[start - 1].isLetterOrDigit() || this[start - 1] == '\'')) start--
        return start < at && this[start].isDigit()
    }

    /** A line of a block comment written with a star, where brackets are prose. */
    private fun String.isCommentBody(): Boolean =
        rules == IndentRules.C_LIKE && trimStart().let { it == "*" || it.startsWith("* ") }

    private fun String.leadingBlank(): String = takeWhile { it == ' ' || it == '\t' }

    /** The whole of [code] is this label, with nothing after its colon. */
    private fun Regex.isLabel(code: String): Boolean = code.endsWith(':') && !code.endsWith("::") && find(code) != null

    private fun closerOf(opener: Char): Char = when (opener) {
        '{' -> '}'
        '(' -> ')'
        else -> ']'
    }

    private companion object {
        /** `public:`, and Qt's `public slots:` and `signals:`. */
        val ACCESS = Regex("""^\s*(?:(?:public|protected|private)(?:\s+(?:slots|Q_SLOTS))?|signals|Q_SIGNALS)\s*:(?!:)""")
        val CASE = Regex("""^\s*(?:case\b.*|default\s*):(?!:)""")
        val CONTROL = Regex("""^\s*(?:\}\s*)?(?:else\s+)?(?:if(?:\s+constexpr)?|for|while)\s*\(""")
        val ELSE_OR_DO = Regex("""^\s*(?:\}\s*)?(?:else|do)$""")
        val PYTHON_BLOCK_END = Regex("""^\s*(?:return|pass|break|continue|raise)\b""")
        val MAKE_RULE = Regex("""^[^\s#=][^=]*:(?!=)[^=]*$""")

        /** Blocks longer than this are left alone, so that a key press stays fast. */
        const val MAX_LINES_UP = 5000
    }
}
