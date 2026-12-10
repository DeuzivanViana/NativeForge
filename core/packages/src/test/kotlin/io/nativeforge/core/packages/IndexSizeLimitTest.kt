package io.nativeforge.core.packages

import io.nativeforge.core.packages.net.HttpClient
import io.nativeforge.core.packages.net.HttpException
import io.nativeforge.core.packages.net.SizeLimitException
import io.nativeforge.core.packages.net.UrlConnectionHttpClient
import io.nativeforge.core.packages.source.TermuxAptSource
import io.nativeforge.core.toolchain.Abi
import kotlinx.coroutines.runBlocking
import org.apache.commons.compress.compressors.gzip.GzipCompressorOutputStream
import org.tukaani.xz.LZMA2Options
import org.tukaani.xz.XZOutputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** Package indexes are read into memory, so their size is capped. */
class IndexSizeLimitTest {

    private val stanza = """
        Package: ninja
        Architecture: aarch64
        Version: 1.12.1
        Filename: pool/main/n/ninja/ninja_1.12.1_aarch64.deb
        Description: A small build system with a focus on speed
    """.trimIndent()

    /** An index of [count] small stanzas, about 190 bytes each. */
    private fun index(count: Int) = (0 until count).joinToString("\n\n") { stanza.replace("ninja", "ninja$it") }.toByteArray()

    private fun xz(bytes: ByteArray) = ByteArrayOutputStream().also { out ->
        XZOutputStream(out, LZMA2Options()).use { it.write(bytes) }
    }.toByteArray()

    private fun gz(bytes: ByteArray) = ByteArrayOutputStream().also { out ->
        GzipCompressorOutputStream(out).use { it.write(bytes) }
    }.toByteArray()

    /** Serves [files] by URL suffix; anything else is a 404. */
    private fun server(files: (String) -> ByteArray?) = object : HttpClient {
        override suspend fun getBytes(url: String): ByteArray = files(url) ?: throw HttpException(404, url)
        override suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit) = error("unused")
    }

    /** A body that never ends. */
    private val endless = object : InputStream() {
        override fun read(): Int = 'x'.code
        override fun read(b: ByteArray, off: Int, len: Int): Int = len.also { b.fill('x'.code.toByte(), off, off + len) }
    }

    @Test
    fun `a body larger than the limit fails cleanly`() {
        val error = assertFailsWith<SizeLimitException> {
            UrlConnectionHttpClient.readBody(endless, -1, "https://mirror.test/Packages", limit = 100_000)
        }
        assertTrue("https://mirror.test/Packages" in error.message.orEmpty(), error.message)
        assertTrue("100000 bytes" in error.message.orEmpty(), error.message)
    }

    @Test
    fun `a declared length over the limit fails before reading`() {
        val unread = object : InputStream() {
            override fun read(): Int = error("must not be read")
        }
        assertFailsWith<SizeLimitException> {
            UrlConnectionHttpClient.readBody(unread, 100_001, "https://mirror.test/Packages", limit = 100_000)
        }
    }

    @Test
    fun `bodies up to the limit are read whole, with or without a declared length`() {
        val body = ByteArray(100_000) { it.toByte() }
        assertContentEquals(body, UrlConnectionHttpClient.readBody(body.inputStream(), -1, "https://a.test/x", limit = 100_000))
        assertContentEquals(body, UrlConnectionHttpClient.readBody(body.inputStream(), 100_000, "https://a.test/x", limit = 100_000))
        assertEquals(64L * 1024 * 1024, UrlConnectionHttpClient.MAX_BODY_BYTES)
    }

    @Test
    fun `an xz index that unpacks past the limit fails cleanly`() = runBlocking<Unit> {
        // About 1.9 MB unpacked, a few kilobytes packed.
        val packed = xz(index(10_000))
        val http = server { url -> packed.takeIf { url.endsWith("/Packages.xz") } }
        val error = runCatching {
            TermuxAptSource(http, mirrors = listOf("https://mirror.test/t"), maxIndexBytes = 1024 * 1024).fetchIndex(Abi.ARM64_V8A)
        }.exceptionOrNull()
        assertIs<SizeLimitException>(error)
        assertTrue("1 MiB" in error.message.orEmpty(), error.message)
    }

    @Test
    fun `a gzip bomb fails cleanly`() = runBlocking<Unit> {
        // 32 MiB of zeros packs to about 32 KB.
        val packed = gz(ByteArray(32 * 1024 * 1024))
        val http = server { url -> packed.takeIf { url.endsWith("/Packages.gz") } }
        val error = runCatching {
            TermuxAptSource(http, mirrors = listOf("https://mirror.test/t"), maxIndexBytes = 1024 * 1024).fetchIndex(Abi.ARM64_V8A)
        }.exceptionOrNull()
        assertIs<SizeLimitException>(error)
    }

    @Test
    fun `a plain index over the limit fails cleanly`() = runBlocking<Unit> {
        val plain = index(10_000)
        val http = server { url -> plain.takeIf { url.endsWith("/Packages") } }
        val error = runCatching {
            TermuxAptSource(http, mirrors = listOf("https://mirror.test/t"), maxIndexBytes = 1024 * 1024).fetchIndex(Abi.ARM64_V8A)
        }.exceptionOrNull()
        assertIs<SizeLimitException>(error)
    }

    @Test
    fun `an oversized index counts as a broken server and the next one is used`() = runBlocking<Unit> {
        val huge = xz(index(10_000))
        val small = xz(index(3))
        val http = server { url ->
            when {
                url.startsWith("https://huge.test/") && url.endsWith(".xz") -> huge
                url.startsWith("https://good.test/") && url.endsWith(".xz") -> small
                else -> null
            }
        }
        val packages = TermuxAptSource(http, mirrors = listOf("https://huge.test/t", "https://good.test/t"), maxIndexBytes = 1024 * 1024)
            .fetchIndex(Abi.ARM64_V8A)
        assertEquals(listOf("ninja0", "ninja1", "ninja2"), packages.map { it.name })
        assertTrue(packages.all { it.downloadUrl.startsWith("https://good.test/") })
    }

    @Test
    fun `indexes of normal size still unpack with the default limit`() = runBlocking<Unit> {
        // About 1.9 MB unpacked, served each way in turn.
        val text = index(10_000)
        for ((suffix, body) in listOf(".xz" to xz(text), ".gz" to gz(text), "" to text)) {
            val http = server { url -> body.takeIf { url.endsWith("/Packages$suffix") } }
            val packages = TermuxAptSource(http, baseUrl = "https://mirror.test/t").fetchIndex(Abi.ARM64_V8A)
            assertEquals(10_000, packages.size, "Packages$suffix")
        }
        assertEquals(64L * 1024 * 1024, TermuxAptSource.MAX_INDEX_BYTES)
    }
}
