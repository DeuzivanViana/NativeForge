package io.nativeforge.core.common

/**
 * File names chosen by another app (a document provider's display name), made safe to create in
 * a folder of ours: no path, no control characters, not hidden, and short enough for the file system.
 */
object ExternalFileName {

    const val DEFAULT = "file"

    /** File systems on Android allow 255 bytes; this leaves room for a suffix such as `.part`. */
    const val MAX_BYTES = 200

    private const val MAX_EXTENSION = 16

    fun clean(name: String?): String {
        val last = name.orEmpty().substringAfterLast('/').substringAfterLast('\\')
        val visible = last.filterNot(Char::isISOControl).trim().trimStart('.').trim()
        if (visible.isEmpty()) return DEFAULT
        if (visible.toByteArray().size <= MAX_BYTES) return visible
        val extension = visible.substringAfterLast('.', "").let { if (it.isEmpty() || it.length > MAX_EXTENSION) "" else ".$it" }
        return fit(visible.removeSuffix(extension), MAX_BYTES - extension.toByteArray().size) + extension
    }

    /** The longest start of [text] of at most [bytes] UTF-8 bytes that ends on a whole character. */
    private fun fit(text: String, bytes: Int): String {
        var end = 0
        var used = 0
        while (end < text.length) {
            val width = Character.charCount(text.codePointAt(end))
            used += text.substring(end, end + width).toByteArray().size
            if (used > bytes) break
            end += width
        }
        return text.substring(0, end)
    }
}
