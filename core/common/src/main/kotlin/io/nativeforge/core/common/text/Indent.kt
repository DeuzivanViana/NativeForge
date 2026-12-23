package io.nativeforge.core.common.text

/** Replaces the [length] characters at [offset] (a line's indentation) with [spaces] spaces. */
data class IndentEdit(val offset: Int, val length: Int, val spaces: Int)

/** Text to insert, with the caret at [caret] inside it. */
data class Snippet(val text: String, val caret: Int)

/**
 * How a file is indented: [width] columns per step, made of spaces or, with [tabs], of one tab
 * character shown [width] columns wide.
 */
data class Indent(val width: Int, val tabs: Boolean = false) {
    init {
        require(width > 0) { "width must be positive" }
    }

    /** One step. */
    val unit: String = if (tabs) "\t" else " ".repeat(width)

    /** Indentation of [columns] columns. */
    fun of(columns: Int): String =
        if (tabs) "\t".repeat(columns / width) + " ".repeat(columns % width) else " ".repeat(columns)

    /** Columns that the first [end] characters of [line] take on screen. */
    fun columns(line: CharSequence, end: Int = line.length): Int {
        var columns = 0
        for (i in 0 until end) columns += if (line[i] == '\t') width - columns % width else 1
        return columns
    }

    /** What the Tab key inserts at [column] of [line]: up to the next tab stop. */
    fun tabAt(line: CharSequence, column: Int): String =
        if (tabs) unit else " ".repeat(width - columns(line, column) % width)

    /**
     * How many characters Backspace deletes at [column] of [line]: in the indentation, the spaces
     * back to the previous tab stop, so that it undoes one Tab; anywhere else, one.
     */
    fun backspaceLength(line: CharSequence, column: Int): Int {
        if (column == 0) return 0
        for (i in 0 until column) if (line[i] != ' ' && line[i] != '\t') return 1
        val columns = columns(line, column)
        val toStop = columns - (columns - 1) / width * width
        var length = 0
        while (length < toStop && length < column && line[column - 1 - length] == ' ') length++
        return length.coerceAtLeast(1)
    }

    /**
     * [template] ready to insert in a line indented with [lineIndent]: `\t` stands for one step
     * and [CARET] for the caret (the end without one).
     */
    fun expand(template: String, lineIndent: String): Snippet {
        val text = template.replace("\t", unit).replace("\n", "\n" + lineIndent)
        val caret = text.indexOf(CARET)
        return if (caret < 0) Snippet(text, text.length) else Snippet(text.removeRange(caret, caret + 1), caret)
    }

    companion object {
        /** Caret mark in [expand]'s templates; not a character that C or C++ code uses. */
        const val CARET = '¦'

        private const val SAMPLE_LINES = 2000

        /** A line further in than this many steps is aligned with something, not indented. */
        private const val MAX_STEPS = 2
        private val WIDTHS = 2..8

        /** True when most of the indented [lines] start with a tab. One space (` * `) is no indentation. */
        fun usesTabs(lines: Sequence<String>): Boolean {
            var tabs = 0
            var spaces = 0
            lines.take(SAMPLE_LINES).forEach { line ->
                if (line.startsWith("\t")) tabs++ else if (line.startsWith("  ")) spaces++
            }
            return tabs > spaces
        }

        /** The step, in spaces, that [lines] use most; null when nothing is indented with spaces. */
        fun detectWidth(lines: Sequence<String>): Int? {
            val votes = IntArray(WIDTHS.last + 1)
            var previous = 0
            for (line in lines.take(SAMPLE_LINES)) {
                val columns = line.indexOfFirst { it != ' ' }
                // Blank lines, tabs and the ` * ` of comments say nothing about the step.
                if (columns < 0 || line[columns] == '\t' || line[columns] == '*' || line[columns] == '\r') continue
                val step = columns - previous
                if (step in WIDTHS) votes[step]++
                previous = columns
            }
            return WIDTHS.maxBy { votes[it] }.takeIf { votes[it] > 0 }
        }

        /**
         * Edits that change the indentation of [text] from [from] to [to] spaces per step. Lines
         * aligned with something above them (arguments under a `(`, the ` * ` of comments) keep
         * their distance to the line they belong to; lines with tabs are left alone.
         */
        fun convert(text: String, from: Int, to: Int): List<IndentEdit> {
            if (from == to) return emptyList()
            val edits = ArrayList<IndentEdit>()
            // The indented lines around the current one, outermost first: old column to new column.
            val enclosing = ArrayList<Pair<Int, Int>>()
            var start = 0
            while (start < text.length) {
                var end = start
                while (end < text.length && text[end] == ' ') end++
                if (end == text.length || text[end] != '\t') {
                    val columns = end - start
                    val blank = end == text.length || text[end] == '\n' || text[end] == '\r'
                    val outer = enclosing.lastOrNull { it.first <= columns } ?: (0 to 0)
                    val deeper = columns - outer.first
                    val isStep = deeper % from == 0 && deeper <= MAX_STEPS * from
                    val converted = outer.second + if (isStep) deeper / from * to else deeper
                    if (converted != columns) edits += IndentEdit(start, columns, converted)
                    if (isStep && !blank) {
                        while (enclosing.isNotEmpty() && enclosing.last().first >= columns) enclosing.removeAt(enclosing.lastIndex)
                        enclosing += columns to converted
                    }
                }
                val newline = text.indexOf('\n', end)
                start = if (newline < 0) text.length else newline + 1
            }
            return edits
        }

        /**
         * [text] indented with [width] spaces per step, or null when there is nothing to change:
         * it already is, has no indentation, or uses tabs (their width is only how they are shown).
         */
        fun reindent(text: String, width: Int): String? {
            if (usesTabs(text.lineSequence())) return null
            val from = detectWidth(text.lineSequence()) ?: return null
            val edits = convert(text, from, width)
            if (edits.isEmpty()) return null
            return buildString(text.length) {
                var copied = 0
                for (edit in edits) {
                    append(text, copied, edit.offset)
                    repeat(edit.spaces) { append(' ') }
                    copied = edit.offset + edit.length
                }
                append(text, copied, text.length)
            }
        }
    }
}
