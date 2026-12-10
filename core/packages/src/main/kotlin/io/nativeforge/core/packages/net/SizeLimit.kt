package io.nativeforge.core.packages.net

import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream

/**
 * A download or an unpacked file was larger than the limit set for it. Package indexes are
 * read into memory, so a broken or hostile server (users can add their own repositories)
 * must not be able to make the IDE run out of memory: it gets this error instead.
 */
class SizeLimitException(what: String, val limitBytes: Long) :
    IOException("$what is larger than ${describeSize(limitBytes)}; refusing to read it")

/** Reads this stream to the end, failing with [SizeLimitException] once it passes [limitBytes]. */
internal fun InputStream.readAtMost(limitBytes: Long, what: String): ByteArray {
    val output = ByteArrayOutputStream()
    val buffer = ByteArray(DEFAULT_BUFFER_SIZE)
    var total = 0L
    while (true) {
        val count = read(buffer)
        if (count < 0) break
        total += count
        if (total > limitBytes) throw SizeLimitException(what, limitBytes)
        output.write(buffer, 0, count)
    }
    return output.toByteArray()
}

private const val MIB = 1024L * 1024

private fun describeSize(bytes: Long): String =
    if (bytes >= MIB && bytes % MIB == 0L) "${bytes / MIB} MiB" else "$bytes bytes"
