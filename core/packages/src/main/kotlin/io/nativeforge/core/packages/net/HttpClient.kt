package io.nativeforge.core.packages.net

import java.io.File

/** Network abstraction so the package manager can be tested without a network. */
interface HttpClient {
    /**
     * Reads a small file such as a package index into memory. Implementations may refuse a
     * body that is too large (see [UrlConnectionHttpClient.MAX_BODY_BYTES]); archives go
     * through [download] instead.
     */
    suspend fun getBytes(url: String): ByteArray

    /** Downloads [url] to [destination], reporting `(bytesRead, totalBytes)`. */
    suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit = { _, _ -> })
}

class HttpException(val statusCode: Int, url: String) : Exception("HTTP $statusCode for $url")
