package io.nativeforge.core.remote

import io.nativeforge.core.remote.http.HttpParser
import io.nativeforge.core.remote.http.HttpResponse
import io.nativeforge.core.remote.http.HttpServer
import io.nativeforge.core.remote.http.HttpServerOptions
import io.nativeforge.core.remote.http.Respond
import io.nativeforge.core.remote.http.Upgrade
import io.nativeforge.core.remote.http.WebSocket
import io.nativeforge.core.remote.http.WebSocketListener
import io.nativeforge.core.remote.security.NetworkPolicy
import java.io.ByteArrayInputStream
import java.io.InputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketTimeoutException
import java.util.Base64
import java.util.concurrent.CompletableFuture
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** Bugs and hostile clients must end one connection, never the server (or, on Android, the app). */
class HttpServerRobustnessTest {
    private val uncaught = CopyOnWriteArrayList<Throwable>()
    private val previousHandler = Thread.getDefaultUncaughtExceptionHandler()
    private val servers = mutableListOf<HttpServer>()

    init {
        Thread.setDefaultUncaughtExceptionHandler { _, e -> uncaught += e }
    }

    @AfterTest
    fun tearDown() {
        servers.forEach { it.stop() }
        Thread.setDefaultUncaughtExceptionHandler(previousHandler)
    }

    private fun start(
        listener: WebSocketListener = object : WebSocketListener {},
        acceptLocal: (InetAddress) -> Boolean = { true },
        options: HttpServerOptions = HttpServerOptions(),
        socket: ServerSocket = ServerSocket(0, 50, InetAddress.getLoopbackAddress()),
        answer: () -> HttpResponse = { HttpResponse.text(200, "ok") },
    ): Int {
        val server = HttpServer(
            serverSocket = socket,
            handler = { request -> if (request.isWebSocketUpgrade) Upgrade(listener) else Respond(answer()) },
            logger = SilentLogger,
            options = options,
            acceptLocal = acceptLocal,
        )
        server.start()
        servers += server
        return socket.localPort
    }

    private fun get(port: Int): String = Socket(InetAddress.getLoopbackAddress(), port).use { s ->
        s.soTimeout = 5000
        s.getOutputStream().write("GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n".toByteArray())
        String(s.getInputStream().readBytes())
    }

    private fun upgrade(port: Int, afterHandshake: (Socket) -> Unit) = Socket(InetAddress.getLoopbackAddress(), port).use { s ->
        s.soTimeout = 5000
        val key = Base64.getEncoder().encodeToString(ByteArray(16))
        s.getOutputStream().write(
            ("GET /ws HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n" +
                "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: $key\r\n\r\n").toByteArray(),
        )
        // Skip the 101 response head.
        val input = s.getInputStream()
        var matched = 0
        while (matched < 4) {
            val b = input.read()
            if (b < 0) break
            matched = if ((matched % 2 == 0 && b == '\r'.code) || (matched % 2 == 1 && b == '\n'.code)) matched + 1 else 0
        }
        afterHandshake(s)
        // The server closes the connection: reading ends (close frame bytes, then EOF).
        runCatching { while (input.read() >= 0) Unit }
    }

    @Test
    fun `a frame with a negative 64-bit length closes the socket only`() {
        val port = start()
        upgrade(port) { s ->
            // Length 0x80000000FFFFFFFF: negative as a Long, -1 as an Int.
            val length = byteArrayOf(0x80.toByte(), 0, 0, 0, -1, -1, -1, -1)
            s.getOutputStream().write(byteArrayOf(0x82.toByte(), (0x80 or 127).toByte()) + length + byteArrayOf(1, 2, 3, 4))
            s.getOutputStream().flush()
        }
        assertTrue("ok" in get(port))
        Thread.sleep(100)
        assertTrue(uncaught.isEmpty(), uncaught.toString())
    }

    @Test
    fun `a listener that throws ends its connection, not the server`() {
        val port = start(
            object : WebSocketListener {
                override fun onText(socket: WebSocket, text: String) = throw IllegalStateException("bug")
            },
        )
        upgrade(port) { s ->
            val mask = byteArrayOf(1, 2, 3, 4)
            val payload = "hi".toByteArray()
            s.getOutputStream().write(
                byteArrayOf(0x81.toByte(), (0x80 or payload.size).toByte()) + mask +
                    ByteArray(payload.size) { (payload[it].toInt() xor mask[it and 3].toInt()).toByte() },
            )
            s.getOutputStream().flush()
        }
        assertTrue("ok" in get(port))
        Thread.sleep(100)
        assertTrue(uncaught.isEmpty(), uncaught.toString())
    }

    /** A listener that hands over its socket, to send from the test's threads. */
    private class Capture : WebSocketListener {
        val opened = LinkedBlockingQueue<WebSocket>()
        val closed = CountDownLatch(1)
        override fun onOpen(socket: WebSocket) { opened += socket }
        override fun onClose(socket: WebSocket) = closed.countDown()
    }

    /** Sends to [socket] on another thread until sending fails; the result completes then. */
    private fun flood(socket: WebSocket): CompletableFuture<Unit> = CompletableFuture<Unit>().also { done ->
        thread(isDaemon = true) {
            val block = ByteArray(1024 * 1024)
            while (runCatching { socket.sendBinary(block) }.isSuccess) Unit
            done.complete(Unit)
        }
    }

    @Test
    fun `a browser that stops reading is dropped instead of blocking the sender forever`() {
        val capture = Capture()
        val port = start(capture, options = HttpServerOptions(writeTimeoutMillis = 500))
        upgrade(port) {
            val sending = flood(capture.opened.poll(5, TimeUnit.SECONDS)!!)
            sending.get(10, TimeUnit.SECONDS)
            assertTrue(capture.closed.await(5, TimeUnit.SECONDS), "the connection was not released")
        }
    }

    @Test
    fun `closing a socket does not wait for a sender blocked on it`() {
        val capture = Capture()
        val port = start(capture, options = HttpServerOptions(writeTimeoutMillis = 600_000))
        upgrade(port) {
            val socket = capture.opened.poll(5, TimeUnit.SECONDS)!!
            val sending = flood(socket)
            Thread.sleep(500)
            CompletableFuture.runAsync { socket.ping(); socket.close() }.get(10, TimeUnit.SECONDS)
            sending.get(10, TimeUnit.SECONDS)
        }
    }

    @Test
    fun `a response nobody reads gives its connection back`() {
        val port = start(
            options = HttpServerOptions(maxConnections = 1, writeTimeoutMillis = 500),
            answer = { HttpResponse(200, "application/octet-stream", ByteArray(32 * 1024 * 1024)) },
        )
        Socket(InetAddress.getLoopbackAddress(), port).use { s ->
            s.getOutputStream().write("GET / HTTP/1.1\r\nHost: x\r\n\r\n".toByteArray())
            val server = servers.last()
            val deadline = System.currentTimeMillis() + 10_000
            Thread.sleep(200)
            while (server.trackedPeers != 0 && System.currentTimeMillis() < deadline) Thread.sleep(20)
            assertEquals(0, server.trackedPeers)
        }
    }

    @Test
    fun `a socket whose opening fails is still closed for its listener`() {
        val closed = CountDownLatch(1)
        val port = start(
            object : WebSocketListener {
                override fun onOpen(socket: WebSocket) = throw java.io.IOException("the browser went away during the replay")
                override fun onClose(socket: WebSocket) = closed.countDown()
            },
        )
        upgrade(port) { assertTrue(closed.await(5, TimeUnit.SECONDS)) }
    }

    @Test
    fun `an error in a handler ends its connection, not the app`() {
        var fail = true
        val port = start(answer = { if (fail) throw StackOverflowError() else HttpResponse.text(200, "ok") })
        runCatching { get(port) }
        fail = false
        assertTrue("ok" in get(port))
        Thread.sleep(100)
        assertTrue(uncaught.isEmpty(), uncaught.toString())
    }

    @Test
    fun `a failed accept does not end the server`() {
        // accept() fails when the process has no file descriptor left, and works again later.
        val flaky = object : ServerSocket(0, 50, InetAddress.getLoopbackAddress()) {
            var failures = 2
            override fun accept(): Socket = if (failures-- > 0) throw java.io.IOException("Too many open files") else super.accept()
        }
        assertTrue("ok" in get(start(socket = flaky)))
    }

    @Test
    fun `connections on a refused local address are closed before reading`() {
        val port = start(acceptLocal = { false })
        val reply = runCatching { get(port) }.getOrDefault("")
        assertFalse("ok" in reply)
    }

    @Test
    fun `an address is forgotten once its connections close`() {
        // One entry per address that ever connected would grow for as long as the server runs.
        val port = start()
        val server = servers.last()
        repeat(3) { assertTrue("ok" in get(port)) }
        val deadline = System.currentTimeMillis() + 5_000
        while (server.trackedPeers != 0 && System.currentTimeMillis() < deadline) Thread.sleep(10)
        assertEquals(0, server.trackedPeers)
    }

    @Test
    fun `one peer cannot hold every connection`() {
        val port = start(options = HttpServerOptions(maxConnections = 8, maxConnectionsPerPeer = 2))
        val idle = List(2) { Socket(InetAddress.getLoopbackAddress(), port) }
        try {
            Thread.sleep(200)
            // A third connection from the same address is closed at once.
            Socket(InetAddress.getLoopbackAddress(), port).use { s ->
                s.soTimeout = 5000
                runCatching { s.getOutputStream().write("GET / HTTP/1.1\r\nHost: x\r\n\r\n".toByteArray()) }
                assertEquals(-1, runCatching { s.getInputStream().read() }.getOrDefault(-1))
            }
        } finally {
            idle.forEach { it.close() }
        }
        Thread.sleep(200)
        assertTrue("ok" in get(port))
    }

    @Test
    fun `the request head must arrive within the deadline`() {
        var now = 0L
        // Every byte arrives 100 ms after the previous one.
        val slow = object : InputStream() {
            val bytes = "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Padding: aaaaaaaaaaaaaaaaaaaa\r\n\r\n".toByteArray()
            var i = 0
            override fun read(): Int { now += 100; return if (i < bytes.size) bytes[i++].toInt() else -1 }
        }
        assertFailsWith<SocketTimeoutException> {
            HttpParser.read(slow, InetAddress.getLoopbackAddress(), 4096, { 1024 }, headDeadlineMillis = 2000, clock = { now })
        }
        val fast = ByteArrayInputStream("GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n".toByteArray())
        assertEquals("/", HttpParser.read(fast, InetAddress.getLoopbackAddress(), 4096, { 1024 }, headDeadlineMillis = 2000, clock = { 0L })!!.path)
    }

    @Test
    fun `the body limit depends on the request headers`() {
        val raw = "POST /api/pair HTTP/1.1\r\nHost: x\r\nContent-Length: 5000\r\n\r\n" + "a".repeat(5000)
        val limit = { headers: Map<String, String> -> if (headers["cookie"] == "ok") 10_000 else 1000 }
        assertFailsWith<io.nativeforge.core.remote.http.HttpProtocolException> {
            HttpParser.read(ByteArrayInputStream(raw.toByteArray()), InetAddress.getLoopbackAddress(), 4096, limit)
        }
        val withCookie = raw.replace("Host: x\r\n", "Host: x\r\nCookie: ok\r\n")
        assertEquals(5000, HttpParser.read(ByteArrayInputStream(withCookie.toByteArray()), InetAddress.getLoopbackAddress(), 4096, limit)!!.body.size)
    }

    @Test
    fun `mobile data interfaces are recognised`() {
        listOf("rmnet_data0", "rmnet0", "ccmni1", "v4-rmnet_data2", "clat4", "pdp_ip0", "wwan0", "seth_lte0").forEach {
            assertTrue(NetworkPolicy.isCellularInterface(it), it)
        }
        listOf("wlan0", "tun0", "ap0", "swlan0", "rndis0", "eth0", "lo").forEach {
            assertFalse(NetworkPolicy.isCellularInterface(it), it)
        }
        assertTrue(NetworkPolicy.isCellularInterface("radio7", setOf("radio7")))
        assertTrue(NetworkPolicy.isCellularInterface("v4-radio7", setOf("radio7")))
    }
}
