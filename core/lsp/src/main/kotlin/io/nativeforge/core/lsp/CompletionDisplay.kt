package io.nativeforge.core.lsp

/** A suggestion split into the parts a list shows with different weight. */
data class CompletionDisplay(
    /** What is inserted, with its qualifier when the server gives one: `DrawText`, `std::sort`. */
    val name: String,
    /** Parameters or template arguments after the name; empty for a plain name. */
    val signature: String,
    /** Return or value type, or the number of overloads. */
    val type: String?,
    /** Header, as written after `#include`, that accepting the suggestion adds to the file. */
    val addsInclude: String?,
) {
    companion object {
        /** clangd puts this before a label whose header it will include. */
        private const val INSERTS_INCLUDE_MARK = '•'
        private val INCLUDE = Regex("""^\s*#\s*(?:include|import)\s*(<[^>]+>|"[^"]+")""")

        fun of(item: CompletionItem): CompletionDisplay {
            val label = item.label.trimStart(INSERTS_INCLUDE_MARK, ' ')
            val end = nameEnd(label, item.filterText)
            return CompletionDisplay(
                name = label.substring(0, end),
                signature = label.substring(end),
                type = item.detail?.lineSequence()?.first()?.trim()?.removeSurrounding("[", "]")?.ifEmpty { null },
                addsInclude = item.additionalTextEdits.firstNotNullOfOrNull { INCLUDE.find(it.newText)?.groupValues?.get(1) },
            )
        }

        /** The filter text is the bare name, so brackets that belong to it (`operator()`) stay in. */
        private fun nameEnd(label: String, filterText: String?): Int {
            if (!filterText.isNullOrEmpty()) {
                val start = label.indexOf(filterText)
                if (start >= 0) return start + filterText.length
            }
            return label.indexOfAny(charArrayOf('(', '<')).takeIf { it > 0 } ?: label.length
        }

        /** Letters of [name] that [typed] matches, ignoring case: its start, else one run, else scattered letters. */
        fun matches(name: String, typed: String): List<IntRange> {
            if (typed.isEmpty()) return emptyList()
            val run = name.indexOf(typed, ignoreCase = true)
            if (run >= 0) return listOf(run until run + typed.length)
            val ranges = mutableListOf<IntRange>()
            var from = 0
            for (letter in typed) {
                val at = name.indexOf(letter, from, ignoreCase = true)
                if (at < 0) return emptyList()
                val last = ranges.lastOrNull()
                if (last != null && last.last == at - 1) ranges[ranges.lastIndex] = last.first..at else ranges += at..at
                from = at + 1
            }
            return ranges
        }
    }
}
