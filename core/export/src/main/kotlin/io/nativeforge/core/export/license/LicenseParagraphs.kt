package io.nativeforge.core.export.license

/** Prepares license texts, written for 80 columns, for narrow screens. The words stay as they are. */
object LicenseParagraphs {
    /** From this length on, a line ended because it was full, not because its author ended it. */
    private const val FULL_LINE = 50
    private val BLANK_LINES = Regex("\\n\\s*\\n")
    private val LIST_ITEM = Regex("""([-*•]|\(?\w{1,3}[.)])\s.*""")

    /** The paragraphs of [text], each with its full lines joined so that the screen wraps them. */
    fun of(text: String): List<String> =
        text.replace("\r\n", "\n").split(BLANK_LINES).map { it.trim('\n') }.filter { it.isNotBlank() }.map(::joinLines)

    private fun joinLines(paragraph: String): String {
        val lines = paragraph.lines().map { it.trimEnd() }
        return buildString {
            lines.forEachIndexed { index, line ->
                if (index == 0) { append(line); return@forEachIndexed }
                val previous = lines[index - 1]
                val continues = previous.length >= FULL_LINE && indent(previous) == indent(line) &&
                    !LIST_ITEM.matches(line.trimStart()) && !line.trimStart().startsWith("Copyright")
                if (continues) append(' ').append(line.trimStart()) else append('\n').append(line)
            }
        }
    }

    private fun indent(line: String) = line.length - line.trimStart().length
}
