package io.nativeforge.core.project

/**
 * Text from a project's own files, made safe to show: a cloned `nativeforge.json` must not be able
 * to break a line or reverse the reading order of what the user is asked to confirm.
 */
internal object DisplayText {
    private fun isDeceptive(c: Char): Boolean =
        c.isISOControl() || c in '\u202A'..'\u202E' || c in '\u2066'..'\u2069' || c in "\u200B\u200E\u200F\u061C\u2028\u2029\uFEFF"

    /** [text] without control characters, line separators and invisible direction marks. */
    fun withoutControls(text: String): String = text.filterNot(::isDeceptive)

    /** [text] with those characters written out (`\u202E`), so they can be seen. */
    fun visible(text: String): String =
        if (text.none(::isDeceptive)) text
        else buildString { text.forEach { c -> if (isDeceptive(c)) append("\\u%04X".format(c.code)) else append(c) } }
}
