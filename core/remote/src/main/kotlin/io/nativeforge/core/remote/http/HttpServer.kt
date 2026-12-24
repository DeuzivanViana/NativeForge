package io.nativeforge.core.remote.http

import io.nativeforge.core.common.Logger
import io.nativeforge.core.remote.security.NetworkPolicy
import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketException
import java.nio.charset.StandardCharsets
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.Semaphore
import java.util.concurrent.atomic.AtomicInteger
import java.util.zip.Deflater
import java.util.zip.GZIPOutputStream
import javax.net.ssl.SSLSocket

/** What a [HttpHandler] answers: a response, a streamed file, or a WebSocket upgrade. */
sealed interface HttpReply

class Respond(val response: HttpResponse) : HttpReply

/** Streams [length] bytes from [open] (downloads); never compressed or buffered whole. */
class RespondStream(
    val status: Int,
    val contentType: String,
    val length: Long,
    val headers: Map<String, String>,
    val open: () -> InputStream,
) : HttpReply

class Upgrade(val listener: WebSocketListener, val headers: Map<String, String> = emptyMap()) : HttpReply

fun interface HttpHandler {
    /** Called on a worker thread. [HttpResponse.headers] may be extended by [decorate]. */
    fun handle(request: HttpRequest): HttpReply
}

/** Server limits and timeouts. */
data class HttpServerOptions(
    val maxConnections: Int = 48,
    val maxHeaderBytes: Int = 16 * 1024,
    val maxBodyBytes: Int = 32 * 1024 * 1024,
    /**
     * Body limit for requests that are not from a signed-in browser (pairing): small, so that
     * strangers on the network cannot make the phone allocate [maxBodyBytes] per connection.
     */
    val maxUntrustedBodyBytes: Int = 64 * 1024,
    /** Connections one address may hold at once, so one peer cannot take every slot. */
    val maxConnectionsPerPeer: Int = 32,
    val maxWebSocketMessageBytes: Int = 8 * 1024 * 1024,
    /** Time allowed for the TLS handshake and for each request to arrive. */
    val requestTimeoutMillis: Int = 20_000,
    /** How long a keep-alive connection may stay idle between requests. */
    val keepAliveMillis: Int = 75_000,
    /** The same for a client that is not signed in: strangers do not get to hold connections for long. */
    val untrustedKeepAliveMillis: Int = 10_000,
    /** Read timeout of WebSockets; the server pings more often than this. */
    val webSocketTimeoutMillis: Int = 120_000,
    /**
     * How long a write may make no progress (a peer that stopped reading: a sleeping laptop, a
     * lost Wi-Fi, a hostile client) before the connection is dropped.
     */
    val writeTimeoutMillis: Int = 15_000,
)

/**
 * A small HTTP/1.1 server with keep-alive, gzip and WebSocket upgrades, on blocking sockets
 * (one worker thread per connection, at most [HttpServerOptions.maxConnections]).
 *
 * [serverSocket] decides the transport: an `SSLServerSocket` gives HTTPS. [acceptPeer] (the
 * remote address) and [acceptLocal] (the address of this device the connection arrived on)
 * run before anything is read from a connection, so refused peers never reach the parser.
 * [isTrusted] tells, from a request's headers, whether it comes from a signed-in client: only
 * those may send bodies over [HttpServerOptions.maxUntrustedBodyBytes].
 * [decorate] adds headers every response carries (security headers).
 */
class HttpServer(
    private val serverSocket: ServerSocket,
    private val handler: HttpHandler,
    private val logger: Logger,
    private val options: HttpServerOptions = HttpServerOptions(),
    private val acceptPeer: (InetAddress) -> Boolean = { true },
    private val acceptLocal: (InetAddress) -> Boolean = { true },
    private val isTrusted: (Map<String, String>) -> Boolean = { true },
    private val decorate: (HttpRequest?, MutableMap<String, String>) -> Unit = { _, _ -> },
) {
    private val slots = Semaphore(options.maxConnections)
    private val threadIds = AtomicInteger()
    private val workers: ExecutorService = Executors.newCachedThreadPool { runnable ->
        Thread(runnable, "nf-http-${threadIds.incrementAndGet()}").apply { isDaemon = true }
    }
    private val connections = java.util.Collections.newSetFromMap(java.util.concurrent.ConcurrentHashMap<GuardedConnection, Boolean>())
    /** Open connections per peer ([NetworkPolicy.peerKey]); a peer leaves the map with its last connection. */
    private val perPeer = java.util.concurrent.ConcurrentHashMap<String, Int>()
    @Volatile private var running = false

    val port: Int get() = serverSocket.localPort

    /** Addresses with an open connection (for tests). */
    internal val trackedPeers: Int get() = perPeer.size

    fun start() {
        running = true
        Thread(::acceptLoop, "nf-http-accept").apply { isDaemon = true }.start()
        Thread(::watchdog, "nf-http-watchdog").apply { isDaemon = true }.start()
    }

    fun stop() {
        running = false
        runCatching { serverSocket.close() }
        // Not toList(): it fails when the last connection ends between its size check and its read.
        connections.forEach { it.abort() }
        workers.shutdownNow()
    }

    /** Drops connections stuck in a TLS handshake or a write (see [GuardedConnection]). */
    private fun watchdog() {
        val pause = (minOf(options.writeTimeoutMillis, options.requestTimeoutMillis) / 4L).coerceIn(50L, WATCHDOG_MILLIS)
        while (running) {
            try {
                Thread.sleep(pause)
            } catch (_: InterruptedException) {
                return
            }
            for (connection in connections) {
                if (!connection.isOverdue) continue
                logger.info(TAG, "Dropped ${connection.socket.inetAddress?.hostAddress}: it stopped answering")
                // On a worker: closing one socket must not hold up the check of the others.
                runCatching { workers.execute(connection::abort) }
            }
        }
    }

    private fun acceptLoop() {
        while (running) {
            val socket = try {
                serverSocket.accept()
            } catch (e: IOException) {
                if (!running || serverSocket.isClosed) break
                // The process ran out of file descriptors, or the peer was gone already. Ending
                // here would leave a server that looks running and never answers again.
                logger.warn(TAG, "accept failed", e)
                Thread.sleep(ACCEPT_RETRY_MILLIS)
                continue
            }
            val peer = socket.inetAddress
            val accepted = runCatching { acceptPeer(peer) && acceptLocal(socket.localAddress) }.getOrDefault(false)
            if (!accepted) {
                logger.warn(TAG, "Refused connection from ${peer.hostAddress} to ${socket.localAddress?.hostAddress} (not a local network)", null)
                runCatching { socket.close() }
                continue
            }
            if (!takePeerSlot(peer)) {
                runCatching { socket.close() }
                continue
            }
            if (!slots.tryAcquire()) {
                releasePeerSlot(peer)
                runCatching { socket.close() }
                continue
            }
            val connection = GuardedConnection(socket, options.writeTimeoutMillis)
            connections += connection
            try {
                workers.execute {
                    try {
                        serve(connection)
                    } finally {
                        connection.close()
                        connections -= connection
                        releasePeerSlot(peer)
                        slots.release()
                    }
                }
            } catch (e: java.util.concurrent.RejectedExecutionException) {
                // Stopping.
                connections -= connection
                runCatching { socket.close() }
                releasePeerSlot(peer)
                slots.release()
            }
        }
    }

    /** Counts a connection from [peer]; false when it already holds its share. */
    private fun takePeerSlot(peer: InetAddress): Boolean {
        var taken = false
        perPeer.compute(NetworkPolicy.peerKey(peer)) { _, open ->
            val count = open ?: 0
            if (count < options.maxConnectionsPerPeer) {
                taken = true
                count + 1
            } else {
                count
            }
        }
        return taken
    }

    private fun releasePeerSlot(peer: InetAddress) {
        perPeer.computeIfPresent(NetworkPolicy.peerKey(peer)) { _, open -> if (open <= 1) null else open - 1 }
    }

    private fun serve(connection: GuardedConnection) {
        val socket = connection.socket
        try {
            socket.soTimeout = options.requestTimeoutMillis
            socket.tcpNoDelay = true
            (socket as? SSLSocket)?.let { tls -> connection.within(options.requestTimeoutMillis) { tls.startHandshake() } }
            val input = BufferedInputStream(socket.getInputStream(), 16 * 1024)
            val output = BufferedOutputStream(connection.output(), 16 * 1024)
            var first = true
            var trusted = false
            while (running) {
                if (!first) socket.soTimeout = if (trusted) options.keepAliveMillis else options.untrustedKeepAliveMillis
                first = false
                val request = try {
                    HttpParser.read(
                        input = input,
                        remote = socket.inetAddress,
                        maxHeaderBytes = options.maxHeaderBytes,
                        maxBodyBytes = { headers -> if (isTrusted(headers)) options.maxBodyBytes else options.maxUntrustedBodyBytes },
                        headDeadlineMillis = options.requestTimeoutMillis.toLong(),
                    ) ?: return
                } catch (e: HttpProtocolException) {
                    writeResponse(output, null, HttpResponse.error(e.status, e.message ?: "Bad request"), keepAlive = false)
                    return
                }
                socket.soTimeout = options.requestTimeoutMillis
                trusted = isTrusted(request.headers)
                val reply = try {
                    handler.handle(request)
                } catch (e: Exception) {
                    logger.error(TAG, "Handler failed for ${request.method} ${request.path}", e)
                    Respond(HttpResponse.error(500, "Internal error"))
                }
                // A refused WebSocket upgrade ends the connection: the client will not reuse it.
                val keepAlive = request.keepAlive && !request.isWebSocketUpgrade
                when (reply) {
                    is Respond -> writeResponse(output, request, reply.response, keepAlive)
                    is RespondStream -> writeStream(output, request, reply)
                    is Upgrade -> {
                        upgrade(connection, input, output, request, reply)
                        return
                    }
                }
                if (!keepAlive) return
            }
        } catch (e: SocketException) {
            // Peer went away.
        } catch (e: IOException) {
            // Timeout, TLS failure (for example plain HTTP on the HTTPS port) or EOF.
        } catch (e: Throwable) {
            // Never let one connection's bug escape the worker: on Android an uncaught
            // exception on any thread ends the whole app. Errors too: a request that runs out
            // of memory or stack fails alone.
            runCatching { logger.error(TAG, "Connection failed", e) }
        }
    }

    private fun writeResponse(output: OutputStream, request: HttpRequest?, response: HttpResponse, keepAlive: Boolean) {
        val headers = LinkedHashMap(response.headers)
        decorate(request, headers)
        var body = response.body
        if (request != null && shouldCompress(request, response, headers)) {
            body = gzip(body)
            headers["Content-Encoding"] = "gzip"
            headers["Vary"] = "Accept-Encoding"
        }
        response.contentType?.let { headers["Content-Type"] = it }
        headers["Content-Length"] = body.size.toString()
        headers["Connection"] = if (keepAlive) "keep-alive" else "close"
        writeHead(output, response.status, headers)
        if (request?.method != "HEAD" && response.status != 304 && response.status != 204) output.write(body)
        output.flush()
    }

    private fun writeStream(output: OutputStream, request: HttpRequest, reply: RespondStream) {
        val headers = LinkedHashMap(reply.headers)
        decorate(request, headers)
        headers["Content-Type"] = reply.contentType
        headers["Content-Length"] = reply.length.toString()
        headers["Connection"] = if (request.keepAlive) "keep-alive" else "close"
        writeHead(output, reply.status, headers)
        if (request.method != "HEAD") {
            reply.open().use { input ->
                var remaining = reply.length
                val buffer = ByteArray(64 * 1024)
                while (remaining > 0) {
                    val n = input.read(buffer, 0, minOf(buffer.size.toLong(), remaining).toInt())
                    if (n < 0) throw IOException("File shrank while sending")
                    output.write(buffer, 0, n)
                    remaining -= n
                }
            }
        }
        output.flush()
    }

    private fun upgrade(connection: GuardedConnection, input: InputStream, output: OutputStream, request: HttpRequest, reply: Upgrade) {
        val key = request.header("sec-websocket-key")
        if (request.header("sec-websocket-version") != "13" || !WebSocket.isValidKey(key)) {
            writeResponse(output, request, HttpResponse.error(400, "Bad WebSocket handshake"), keepAlive = false)
            return
        }
        val headers = LinkedHashMap(reply.headers)
        decorate(request, headers)
        headers["Upgrade"] = "websocket"
        headers["Connection"] = "Upgrade"
        headers["Sec-WebSocket-Accept"] = WebSocket.acceptKey(key!!)
        writeHead(output, 101, headers)
        output.flush()
        connection.socket.soTimeout = options.webSocketTimeoutMillis
        WebSocket(connection, input, output, options.maxWebSocketMessageBytes).run(reply.listener)
    }

    private fun writeHead(output: OutputStream, status: Int, headers: Map<String, String>) {
        val head = StringBuilder(256)
        head.append("HTTP/1.1 ").append(status).append(' ').append(reasonPhrase(status)).append("\r\n")
        for ((name, value) in headers) {
            // Header injection guard: values come partly from file names and user input.
            require(name.none { it == '\r' || it == '\n' || it == ':' } && value.none { it == '\r' || it == '\n' }) { "Bad header" }
            head.append(name).append(": ").append(value).append("\r\n")
        }
        head.append("\r\n")
        output.write(head.toString().toByteArray(StandardCharsets.UTF_8))
    }

    private fun shouldCompress(request: HttpRequest, response: HttpResponse, headers: Map<String, String>): Boolean {
        if (headers.containsKey("Content-Encoding") || response.body.size < MIN_GZIP_BYTES) return false
        if (request.header("accept-encoding")?.contains("gzip") != true) return false
        return isCompressible(response.contentType)
    }

    companion object {
        private const val TAG = "HttpServer"
        private const val MIN_GZIP_BYTES = 1024
        private const val WATCHDOG_MILLIS = 1_000L
        private const val ACCEPT_RETRY_MILLIS = 250L

        fun isCompressible(contentType: String?): Boolean {
            val type = contentType?.substringBefore(';')?.trim() ?: return false
            return type.startsWith("text/") || type in setOf("application/json", "application/javascript", "image/svg+xml", "application/wasm")
        }

        /**
         * Compresses [data]. Responses use the default [level] (fast enough per request);
         * static files are compressed once, so they use the best one.
         */
        fun gzip(data: ByteArray, level: Int = Deflater.DEFAULT_COMPRESSION): ByteArray {
            val out = ByteArrayOutputStream(data.size / 3 + 64)
            object : GZIPOutputStream(out) {
                init { def.setLevel(level) }
            }.use { it.write(data) }
            return out.toByteArray()
        }
    }
}
