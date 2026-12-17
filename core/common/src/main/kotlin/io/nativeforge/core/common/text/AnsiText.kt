package io.nativeforge.core.common.text

/** A color named by an ANSI SGR sequence: an index into the 256-color palette, or 24-bit RGB. */
sealed interface AnsiColor {
    /** 0-7 basic, 8-15 bright, 16-231 the 6x6x6 cube, 232-255 the grey ramp. */
    data class Indexed(val index: Int) : AnsiColor

    /** `0xRRGGBB`, without alpha. */
    data class Rgb(val rgb: Int) : AnsiColor
}

/** Text attributes set by SGR (`ESC [ ... m`) sequences. Null colors mean the view's own colors. */
data class AnsiStyle(
    val foreground: AnsiColor? = null,
    val background: AnsiColor? = null,
    val bold: Boolean = false,
    val faint: Boolean = false,
    val italic: Boolean = false,
    val underline: Boolean = false,
    val inverse: Boolean = false,
) {
    val isDefault: Boolean get() = this == DEFAULT

    companion object {
        val DEFAULT = AnsiStyle()
    }
}

/** [style] applies to characters [start] (inclusive) to [end] (exclusive) of [AnsiLine.text]. */
data class AnsiSpan(val start: Int, val end: Int, val style: AnsiStyle)

/**
 * One line of tool output with its escape sequences taken out: [text] is what is shown and
 * copied, [spans] the styled parts of it (never the default style, never overlapping, in
 * order), and [endStyle] the style in effect after the line, for the next line of the same stream.
 */
data class AnsiLine(val text: String, val spans: List<AnsiSpan>, val endStyle: AnsiStyle) {

    /** The first [maxChars] characters, with the spans cut to fit. */
    fun clip(maxChars: Int): AnsiLine {
        if (text.length <= maxChars) return this
        val kept = spans.mapNotNull { span ->
            if (span.start >= maxChars) null else span.copy(end = minOf(span.end, maxChars))
        }
        return AnsiLine(text.take(maxChars), kept, endStyle)
    }
}

/**
 * Reads the ANSI escape sequences that compilers, CMake, Ninja and programs print to color
 * their output. SGR sequences (colors, bold, italic, underline, inverse) become [AnsiSpan]s;
 * every other sequence (cursor moves, erase line, OSC titles and hyperlinks, charset
 * switches) is removed without effect, since the output is shown as plain lines.
 */
object AnsiText {
    private const val ESC = '\u001b'
    private const val BEL = '\u0007'

    /** [raw] without escape sequences. Returns [raw] itself when it has none. */
    fun strip(raw: String): String {
        if (raw.indexOf(ESC) < 0) return raw
        return parse(raw).text
    }

    /** Parses one line, starting in [initial] (the previous line's [AnsiLine.endStyle]). */
    fun parse(raw: String, initial: AnsiStyle = AnsiStyle.DEFAULT): AnsiLine {
        if (raw.indexOf(ESC) < 0) {
            val spans = if (initial.isDefault || raw.isEmpty()) emptyList() else listOf(AnsiSpan(0, raw.length, initial))
            return AnsiLine(raw, spans, initial)
        }
        val text = StringBuilder(raw.length)
        val spans = ArrayList<AnsiSpan>()
        var style = initial
        var styleStart = 0

        fun closeSpan() {
            val end = text.length
            if (!style.isDefault && end > styleStart) {
                val last = spans.lastOrNull()
                // Neighbouring runs of the same style (a reset followed by the same color) join.
                if (last != null && last.end == styleStart && last.style == style) {
                    spans[spans.size - 1] = last.copy(end = end)
                } else {
                    spans += AnsiSpan(styleStart, end, style)
                }
            }
            styleStart = end
        }

        var i = 0
        val n = raw.length
        while (i < n) {
            val c = raw[i]
            if (c != ESC) {
                text.append(c)
                i++
                continue
            }
            if (i + 1 >= n) break // a lone ESC at the end: the rest of the sequence was cut off
            when (raw[i + 1]) {
                '[' -> {
                    // CSI: parameter bytes 0x30-0x3F, intermediate bytes 0x20-0x2F, one final byte 0x40-0x7E.
                    var j = i + 2
                    while (j < n && raw[j] in '0'..'?') j++
                    val paramsEnd = j
                    while (j < n && raw[j] in ' '..'/') j++
                    if (j >= n) {
                        i = n
                        continue
                    }
                    val final = raw[j]
                    if (final == 'm' && paramsEnd == j) {
                        val next = applySgr(style, raw.substring(i + 2, paramsEnd))
                        if (next != style) {
                            closeSpan()
                            style = next
                        }
                    }
                    i = j + 1
                }
                ']', 'P', '_', '^' -> {
                    // OSC, DCS, APC, PM: a string up to BEL or ESC \ (string terminator).
                    var j = i + 2
                    while (j < n && raw[j] != BEL && !(raw[j] == ESC && j + 1 < n && raw[j + 1] == '\\')) j++
                    i = when {
                        j >= n -> n
                        raw[j] == BEL -> j + 1
                        else -> j + 2
                    }
                }
                '(', ')', '*', '+', '#', '%' -> i = minOf(n, i + 3) // charset designation: ESC ( B
                else -> i += 2 // two-character sequences such as ESC 7, ESC =
            }
        }
        closeSpan()
        return AnsiLine(text.toString(), spans, style)
    }

    /** [style] after the SGR parameters [params] ("1;31", "38;5;208", "" = reset). */
    internal fun applySgr(style: AnsiStyle, params: String): AnsiStyle {
        if (params.isEmpty()) return AnsiStyle.DEFAULT
        val codes = params.split(';', ':').map { it.toIntOrNull() ?: if (it.isEmpty()) 0 else -1 }
        var s = style
        var k = 0
        while (k < codes.size) {
            val code = codes[k]
            when (code) {
                0 -> s = AnsiStyle.DEFAULT
                1 -> s = s.copy(bold = true)
                2 -> s = s.copy(faint = true)
                3 -> s = s.copy(italic = true)
                4 -> s = s.copy(underline = true)
                7 -> s = s.copy(inverse = true)
                22 -> s = s.copy(bold = false, faint = false)
                23 -> s = s.copy(italic = false)
                24 -> s = s.copy(underline = false)
                27 -> s = s.copy(inverse = false)
                in 30..37 -> s = s.copy(foreground = AnsiColor.Indexed(code - 30))
                39 -> s = s.copy(foreground = null)
                in 40..47 -> s = s.copy(background = AnsiColor.Indexed(code - 40))
                49 -> s = s.copy(background = null)
                in 90..97 -> s = s.copy(foreground = AnsiColor.Indexed(code - 90 + 8))
                in 100..107 -> s = s.copy(background = AnsiColor.Indexed(code - 100 + 8))
                38, 48, 58 -> {
                    val (color, used) = extendedColor(codes, k + 1)
                    if (color != null) {
                        s = when (code) {
                            38 -> s.copy(foreground = color)
                            48 -> s.copy(background = color)
                            else -> s // 58: underline color, not shown
                        }
                    }
                    k += used
                }
                else -> Unit // blink, conceal, strike, fonts...: not shown
            }
            k++
        }
        return s
    }

    /**
     * The color of `38;5;n` or `38;2;r;g;b` starting at [from] (just after the 38), and how many
     * codes it takes. An out of range value gives no color but still consumes its codes.
     */
    private fun extendedColor(codes: List<Int>, from: Int): Pair<AnsiColor?, Int> {
        return when (codes.getOrNull(from)) {
            5 -> {
                val index = codes.getOrNull(from + 1) ?: return null to (codes.size - from)
                (if (index in 0..255) AnsiColor.Indexed(index) else null) to 2
            }
            2 -> {
                if (from + 3 >= codes.size) return null to (codes.size - from)
                val (r, g, b) = Triple(codes[from + 1], codes[from + 2], codes[from + 3])
                val valid = r in 0..255 && g in 0..255 && b in 0..255
                (if (valid) AnsiColor.Rgb((r shl 16) or (g shl 8) or b) else null) to 4
            }
            null -> null to 0
            else -> null to 1
        }
    }
}
