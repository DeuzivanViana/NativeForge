package io.nativeforge.core.common.io

import java.io.ByteArrayOutputStream
import java.io.InputStream

/** Up to [limit] bytes from this stream. `InputStream.readNBytes(int)` exists only from Android 13 on. */
fun InputStream.readAtMost(limit: Int): ByteArray {
    val out = ByteArrayOutputStream()
    val buffer = ByteArray(8192)
    while (out.size() < limit) {
        val read = read(buffer, 0, minOf(buffer.size, limit - out.size()))
        if (read < 0) break
        out.write(buffer, 0, read)
    }
    return out.toByteArray()
}
