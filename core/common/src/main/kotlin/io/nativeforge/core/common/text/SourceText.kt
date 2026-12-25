package io.nativeforge.core.common.text

import io.nativeforge.core.common.SafeFiles
import java.io.File
import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException

/**
 * Reads and writes the text files a user edits. Most are UTF-8, but older C code is often
 * Latin-1 (or Windows-1252). Read as UTF-8, its accents would turn into replacement characters,
 * and the next save would write those over the file. So bytes that are not UTF-8 are read as
 * ISO-8859-1, which has a character for every byte, and the file keeps that encoding when saved.
 */
object SourceText {

    fun read(file: File): String = decode(file.readBytes())

    fun decode(bytes: ByteArray): String = utf8OrNull(bytes) ?: String(bytes, Charsets.ISO_8859_1)

    /** Writes [text] over [file] in the encoding the file has now, atomically (see [SafeFiles.writeBytesAtomically]). */
    fun write(file: File, text: String) = SafeFiles.writeBytesAtomically(file, encode(text, file))

    /**
     * The bytes to save [text] with in place of [current]: UTF-8, unless that file exists in
     * another encoding which can also hold [text].
     */
    fun encode(text: String, current: File): ByteArray {
        val utf8 = text.toByteArray(Charsets.UTF_8)
        if (!current.isFile || utf8OrNull(current.readBytes()) != null) return utf8
        if (text.any { it.code > MAX_LATIN1 }) return utf8
        // The rare text whose Latin-1 bytes look like UTF-8 would come back as something else.
        return text.toByteArray(Charsets.ISO_8859_1).takeIf { decode(it) == text } ?: utf8
    }

    private fun utf8OrNull(bytes: ByteArray): String? = try {
        // A new decoder reports malformed input; String(bytes, UTF_8) would replace it.
        Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(bytes)).toString()
    } catch (e: CharacterCodingException) {
        null
    }

    private const val MAX_LATIN1 = 0xFF
}
