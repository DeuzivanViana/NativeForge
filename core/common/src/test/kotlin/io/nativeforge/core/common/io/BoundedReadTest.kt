package io.nativeforge.core.common.io

import java.io.InputStream
import kotlin.test.Test
import kotlin.test.assertContentEquals

class BoundedReadTest {
    private val data = ByteArray(20_000) { it.toByte() }

    /** Gives at most 7 bytes per call, as a zip entry or a socket may. */
    private fun slow(): InputStream = object : InputStream() {
        private val source = data.inputStream()
        override fun read() = source.read()
        override fun read(b: ByteArray, off: Int, len: Int) = source.read(b, off, minOf(len, 7))
    }

    @Test
    fun `reads no more than the limit`() = assertContentEquals(data.copyOf(10_001), slow().readAtMost(10_001))

    @Test
    fun `a shorter stream is read whole`() = assertContentEquals(data, slow().readAtMost(1 shl 20))
}
