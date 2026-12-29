package io.nativeforge.feature.runner.bridge

import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.MalformedURLException
import java.net.URL
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicInteger
import javax.net.ssl.HttpsURLConnection

/** `nf/net.h`: downloads over HTTPS, read piece by piece on the thread of the program that asked. */
object NetBridge {

    private const val TIMEOUT_MS = 20_000
    private const val END = -1
    private const val BROKEN = -2

    private class Download(val connection: HttpURLConnection, val stream: InputStream)

    private val downloads = ConcurrentHashMap<Int, Download>()
    private val lastId = AtomicInteger()

    /** Connects to [url] and writes the number of the download and its size in bytes, or -1 for an unknown one. */
    @JvmStatic
    fun open(url: ByteArray?, out: LongArray): Int = HostBridge.attempt {
        try {
            // Android follows redirects only while they stay with HTTPS.
            val connection = URL(url.textOrEmpty()).openConnection() as? HttpsURLConnection
                ?: return@attempt HostBridge.RESULT_FAILED
            connection.connectTimeout = TIMEOUT_MS
            connection.readTimeout = TIMEOUT_MS
            connection.setRequestProperty("Accept-Encoding", "identity")
            if (connection.responseCode != HttpURLConnection.HTTP_OK) {
                connection.disconnect()
                return@attempt HostBridge.RESULT_FAILED
            }
            val id = lastId.incrementAndGet()
            downloads[id] = Download(connection, connection.inputStream)
            out[0] = id.toLong()
            out[1] = connection.contentLengthLong
            HostBridge.RESULT_OK
        } catch (_: MalformedURLException) {
            HostBridge.RESULT_FAILED
        } catch (_: IOException) {
            HostBridge.RESULT_FAILED
        }
    }

    /** The next bytes of download [id] into [buffer]: how many, [END] or [BROKEN]. */
    @JvmStatic
    fun read(id: Int, buffer: ByteArray): Int = try {
        downloads[id]?.stream?.read(buffer) ?: BROKEN
    } catch (_: IOException) {
        BROKEN
    }

    @JvmStatic
    fun close(id: Int) {
        val download = downloads.remove(id) ?: return
        // First: closing the stream would read what is left of it.
        download.connection.disconnect()
        try {
            download.stream.close()
        } catch (_: IOException) {
            // It is over in any case.
        }
    }
}
