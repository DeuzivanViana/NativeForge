package io.nativeforge.core.common.process

import java.io.Reader

/**
 * Reads lines like [java.io.BufferedReader.readLine], but never holds more than [maxLength]
 * characters: a longer line comes back in pieces of [maxLength]. A program that prints
 * megabytes without a newline (binary output, a progress bar redrawn with `\r`, an endless
 * `yes | tr -d '\n'`) would otherwise grow one string until the app runs out of memory.
 *
 * Lines end at `\n`, `\r\n` or a lone `\r`. Not thread safe.
 */
class BoundedLineReader(private val reader: Reader, private val maxLength: Int = DEFAULT_MAX_LENGTH) {
    private val buffer = CharArray(8192)
    private var position = 0
    private var limit = 0
    private var skipLineFeed = false

    init {
        require(maxLength > 0)
    }

    /** The next line without its terminator, or null at the end of the stream. */
    fun readLine(): String? {
        val line = StringBuilder()
        while (true) {
            if (position == limit) {
                limit = reader.read(buffer, 0, buffer.size)
                position = 0
                if (limit <= 0) {
                    limit = 0
                    return if (line.isEmpty()) null else line.toString()
                }
            }
            val c = buffer[position++]
            if (skipLineFeed) {
                skipLineFeed = false
                if (c == '\n') continue
            }
            when (c) {
                '\n' -> return line.toString()
                '\r' -> {
                    skipLineFeed = true
                    return line.toString()
                }
                else -> {
                    line.append(c)
                    if (line.length >= maxLength) return line.toString()
                }
            }
        }
    }

    companion object {
        /** Compiler diagnostics with long template names fit easily. */
        const val DEFAULT_MAX_LENGTH = 16 * 1024
    }
}
