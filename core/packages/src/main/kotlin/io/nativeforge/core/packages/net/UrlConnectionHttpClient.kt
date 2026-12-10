package io.nativeforge.core.packages.net

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import java.io.File
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL
import kotlin.coroutines.coroutineContext

/**
 * [HttpClient] built on [HttpURLConnection], available on the JVM and Android.
 *
 * HTTPS only: indexes and archives are trusted through checksums that themselves come over
 * this client, so plain `http:` (or `file:`, `ftp:`, `jar:`) URLs and redirects to them are refused.
 */
class UrlConnectionHttpClient(
    private val userAgent: String = "NativeForge-IDE",
    private val timeoutMillis: Int = 30_000,
    /** Largest body [getBytes] reads into memory; larger ones fail with [SizeLimitException]. */
    private val maxBodyBytes: Long = MAX_BODY_BYTES,
) : HttpClient {

    override suspend fun getBytes(url: String): ByteArray = withContext(Dispatchers.IO) {
        open(url).let { connection ->
            try {
                connection.inputStream.use { readBody(it, connection.contentLengthLong, url, maxBodyBytes) }
            } finally {
                connection.disconnect()
            }
        }
    }

    override suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit) =
        withContext(Dispatchers.IO) {
            val connection = open(url)
            try {
                val total = connection.contentLengthLong.takeIf { it > 0 }
                val context = coroutineContext
                connection.inputStream.use { input -> save(input, destination, total, onProgress) { context.ensureActive() } }
            } finally {
                connection.disconnect()
            }
        }

    private fun open(url: String): HttpURLConnection {
        requireHttps(url)
        val connection = URL(url).openConnection() as HttpURLConnection
        connection.connectTimeout = timeoutMillis
        connection.readTimeout = timeoutMillis
        connection.instanceFollowRedirects = true
        connection.setRequestProperty("User-Agent", userAgent)
        val code = connection.responseCode
        if (code !in 200..299) {
            connection.disconnect()
            throw HttpException(code, url)
        }
        // HttpURLConnection never follows a redirect to another protocol, but check where it ended.
        if (!connection.url.protocol.equals("https", ignoreCase = true)) {
            connection.disconnect()
            throw java.io.IOException("Refused a redirect away from HTTPS: ${connection.url}")
        }
        return connection
    }

    companion object {
        /**
         * Limit for [getBytes], which only reads package indexes (archives go through [download]
         * to a file). Termux's compressed indexes are a few MB and its plain `Packages` file
         * 10-30 MB, the bundled `index.json` under 1 MB, so 64 MiB leaves room to grow while a
         * broken or hostile server cannot fill the memory.
         */
        const val MAX_BODY_BYTES: Long = 64L * 1024 * 1024

        /**
         * Reads a response body of at most [limit] bytes. A declared `Content-Length` over the
         * limit fails before reading; the count is still checked while reading, since a server
         * can send no length or a false one.
         */
        internal fun readBody(input: InputStream, declaredLength: Long, url: String, limit: Long): ByteArray {
            val what = "The response from $url"
            if (declaredLength > limit) throw SizeLimitException(what, limit)
            return input.readAtMost(limit, what)
        }

        /**
         * Copies [input] to [destination] through a `.part` file, so [destination] only ever
         * holds a complete download. A failed or cancelled download leaves nothing behind
         * (toolchain archives are tens of megabytes each). [checkActive] throws to cancel.
         */
        internal fun save(
            input: InputStream,
            destination: File,
            total: Long?,
            onProgress: (Long, Long?) -> Unit,
            checkActive: () -> Unit = {},
        ) {
            destination.parentFile?.mkdirs()
            val partial = File(destination.path + ".part")
            try {
                partial.outputStream().use { output ->
                    val buffer = ByteArray(DEFAULT_BUFFER_SIZE * 8)
                    var read = 0L
                    while (true) {
                        checkActive()
                        val count = input.read(buffer)
                        if (count < 0) break
                        output.write(buffer, 0, count)
                        read += count
                        onProgress(read, total)
                    }
                }
            } catch (e: Throwable) {
                partial.delete()
                throw e
            }
            if (destination.exists()) destination.delete()
            check(partial.renameTo(destination)) { "Could not move download to $destination" }
        }

        /** Throws unless [url] is an absolute `https://` URL with a host. */
        fun requireHttps(url: String) {
            val uri = runCatching { java.net.URI(url) }.getOrNull()
            require(uri != null && uri.scheme.equals("https", ignoreCase = true) && !uri.host.isNullOrBlank()) {
                "Only HTTPS downloads are allowed: $url"
            }
        }
    }
}
