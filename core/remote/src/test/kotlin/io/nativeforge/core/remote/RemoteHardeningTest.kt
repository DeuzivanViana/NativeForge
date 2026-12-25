package io.nativeforge.core.remote

import io.nativeforge.core.remote.http.HttpResponse
import io.nativeforge.core.remote.http.HttpServer
import io.nativeforge.core.remote.http.HttpServerOptions
import io.nativeforge.core.remote.http.Respond
import io.nativeforge.core.remote.security.AccessControl
import io.nativeforge.core.remote.security.TlsIdentity
import java.io.BufferedInputStream
import java.io.DataInputStream
import java.io.File
import java.io.InputStream
import java.net.InetAddress
import java.nio.file.Files
import java.security.KeyStore
import java.util.Base64
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLSocket
import javax.net.ssl.TrustManagerFactory
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** Limits that keep strangers on the network from exhausting the server, the trust prompt for builds, and what runs when. */
class RemoteHardeningTest {
    private val dir = Files.createTempDirectory("nf-hardening").toFile()
    private val identity = TlsIdentity.loadOrCreate(File(dir, "tls.p12"))
    private val access = AccessControl(File(dir, "browsers.json"))
    private val backend = FakeBackend(dir)
    private val server = RemoteServer(backend, access, SilentLogger)
    private val port: Int
    private val host get() = "127.0.0.1:$port"
    private val origin get() = "https://$host"

    init {
        val socket = identity.serverSocket(0, InetAddress.getLoopbackAddress())
        port = socket.localPort
        server.start(socket)
    }

    @AfterTest
    fun stop() = server.stop()

    private fun connect(): SSLSocket {
        val trust = KeyStore.getInstance("PKCS12").apply { load(null, null); setCertificateEntry("s", identity.certificate) }
        val context = SSLContext.getInstance("TLS").apply {
            init(null, TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm()).apply { init(trust) }.trustManagers, null)
        }
        return (context.socketFactory.createSocket("127.0.0.1", port) as SSLSocket).apply { soTimeout = 10_000 }
    }

    private fun status(method: String, path: String, headers: Map<String, String>, body: ByteArray): Int = connect().use { socket ->
        val all = linkedMapOf("Host" to host, "Connection" to "close", "Content-Length" to body.size.toString()) + headers
        val head = buildString {
            append("$method $path HTTP/1.1\r\n")
            all.forEach { (k, v) -> append("$k: $v\r\n") }
            append("\r\n")
        }
        socket.outputStream.write(head.toByteArray())
        // The server answers 413 from the head alone and may close before the body is sent.
        runCatching { socket.outputStream.write(body); socket.outputStream.flush() }
        val line = readLine(BufferedInputStream(socket.inputStream))
        line.split(' ')[1].toInt()
    }

    private fun readLine(input: InputStream): String = buildString {
        while (true) {
            val b = input.read()
            if (b < 0 || b == '\n'.code) break
            if (b != '\r'.code) append(b.toChar())
        }
    }

    private fun pairedCookie(): String {
        val code = access.newPairingCode().code
        connect().use { socket ->
            val body = """{"code":"$code"}"""
            socket.outputStream.write(
                ("POST /api/pair HTTP/1.1\r\nHost: $host\r\nOrigin: $origin\r\nConnection: close\r\n" +
                    "Content-Length: ${body.length}\r\n\r\n$body").toByteArray(),
            )
            val text = String(socket.inputStream.readBytes(), Charsets.ISO_8859_1)
            return Regex("Set-Cookie: ([^;]+);", RegexOption.IGNORE_CASE).find(text)!!.groupValues[1]
        }
    }

    @Test
    fun `strangers cannot send big bodies, paired browsers can`() {
        val big = ByteArray(200 * 1024) { 'a'.code.toByte() }
        assertEquals(413, status("POST", "/api/pair", mapOf("Origin" to origin), big))
        val cookie = pairedCookie()
        val auth = mapOf("Cookie" to cookie, "Origin" to origin)
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"big","template":"console","language":"C"}""".toByteArray()))
        assertEquals(200, status("PUT", "/api/file?project=big&path=src/big.c", auth, big))
    }

    @Test
    fun `the TLS handshake must finish within the deadline, however it trickles in`() {
        val socket = identity.serverSocket(0, InetAddress.getLoopbackAddress())
        val http = HttpServer(socket, { Respond(HttpResponse.text(200, "ok")) }, SilentLogger, HttpServerOptions(requestTimeoutMillis = 1_000))
        http.start()
        try {
            java.net.Socket(InetAddress.getLoopbackAddress(), socket.localPort).use { slow ->
                // A ClientHello of 512 bytes, one byte every 100 ms: each read is well within the socket's timeout.
                val hello = byteArrayOf(0x16, 3, 1, 2, 0, 1, 0, 1, 0xFC.toByte(), 3, 3) + ByteArray(501)
                val start = System.nanoTime()
                val sent = hello.takeWhile { byte ->
                    Thread.sleep(100)
                    runCatching { slow.getOutputStream().write(byte.toInt()) }.isSuccess && (System.nanoTime() - start) / 1_000_000 < 8_000
                }
                assertTrue(sent.size in 5..60, "the connection stayed open for ${sent.size} bytes")
            }
        } finally {
            http.stop()
        }
    }

    @Test
    fun `stopping does not wait for a browser that stopped reading`() {
        val cookie = pairedCookie()
        connect().use { socket ->
            val key = Base64.getEncoder().encodeToString(ByteArray(16) { it.toByte() })
            socket.outputStream.write(
                ("GET /ws HTTP/1.1\r\nHost: $host\r\nOrigin: $origin\r\nCookie: $cookie\r\nUpgrade: websocket\r\n" +
                    "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: $key\r\n\r\n").toByteArray(),
            )
            assertTrue(readLine(BufferedInputStream(socket.inputStream)).contains("101"))
            // Theme messages stand for the build log lines a sleeping laptop no longer reads.
            val sending = java.util.concurrent.atomic.AtomicLong()
            kotlin.concurrent.thread(isDaemon = true) { while (sending.incrementAndGet() < 200_000) server.themeChanged() }
            var before = -1L
            while (sending.get() != before) { before = sending.get(); Thread.sleep(500) }
            assertTrue(before < 200_000, "the sender never blocked")
            java.util.concurrent.CompletableFuture.runAsync { server.stop() }.get(10, java.util.concurrent.TimeUnit.SECONDS)
        }
    }

    @Test
    fun `state-changing routes refuse GET and HEAD, which skip the Origin check`() {
        val cookie = pairedCookie()
        val noOrigin = mapOf("Cookie" to cookie)
        val project = """{"name":"sneaky","template":"console","language":"C"}""".toByteArray()
        // HEAD is a read: it lists, it never creates.
        assertEquals(200, status("HEAD", "/api/projects", noOrigin, project))
        assertEquals(405, status("GET", "/api/logout", noOrigin, ByteArray(0)))
        assertEquals(405, status("GET", "/api/terminals/close", noOrigin, """{"id":"t1"}""".toByteArray()))
        assertEquals(200, status("HEAD", "/api/terminals", noOrigin, "{}".toByteArray()))
        assertEquals(0, backend.terminalsStarted, "HEAD must not open a terminal")
        assertEquals(405, status("GET", "/api/fs", noOrigin, ByteArray(0)))
        assertEquals(405, status("GET", "/api/projects/remove", noOrigin, ByteArray(0)))
        assertTrue(File(dir, "projects/sneaky").exists().not(), "HEAD must not create a project")
        assertEquals(200, status("GET", "/api/bootstrap", noOrigin, ByteArray(0)), "still signed in")
        assertEquals(200, status("GET", "/api/projects", noOrigin, ByteArray(0)))
        // Reads keep working, and writes need the same origin as before.
        assertEquals(403, status("POST", "/api/projects", noOrigin, project))
        assertEquals(201, status("POST", "/api/projects", noOrigin + ("Origin" to origin), project))
    }

    @Test
    fun `pages of other origins cannot make the browser read with its session`() {
        // Cookies ignore the port, so SameSite=Strict lets a page served by another app of the
        // phone (same address, another port) send them; Sec-Fetch-Site tells it apart.
        val cookie = mapOf("Cookie" to pairedCookie())
        for (site in listOf("same-site", "cross-site")) {
            assertEquals(403, status("GET", "/api/bootstrap", cookie + ("Sec-Fetch-Site" to site), ByteArray(0)), site)
            assertEquals(403, status("GET", "/api/download?project=x&path=y", cookie + ("Sec-Fetch-Site" to site), ByteArray(0)), site)
        }
        for (site in listOf("same-origin", "none")) {
            assertEquals(200, status("GET", "/api/bootstrap", cookie + ("Sec-Fetch-Site" to site), ByteArray(0)), site)
        }
        // The page itself opens from a link in a message or another page.
        assertEquals(200, status("GET", "/", mapOf("Sec-Fetch-Site" to "cross-site"), ByteArray(0)))
    }

    @Test
    fun `a project from outside asks before building, then builds once trusted`() {
        val cookie = pairedCookie()
        val auth = mapOf("Cookie" to cookie, "Origin" to origin)
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"cloned","template":"console","language":"C"}""".toByteArray()))
        backend.untrusted += "cloned"

        connect().use { socket ->
            val key = Base64.getEncoder().encodeToString(ByteArray(16) { it.toByte() })
            socket.outputStream.write(
                ("GET /ws HTTP/1.1\r\nHost: $host\r\nOrigin: $origin\r\nCookie: $cookie\r\nUpgrade: websocket\r\n" +
                    "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: $key\r\n\r\n").toByteArray(),
            )
            val input = DataInputStream(BufferedInputStream(socket.inputStream))
            assertTrue(readLine(input).contains("101"))
            while (readLine(input).isNotEmpty()) Unit

            sendText(socket, """{"t":"build","project":"cloned"}""")
            val refused = readUntil(input) { "build.untrusted" in it || "build.start" in it }
            assertTrue("build.untrusted" in refused && "\"risks\"" in refused, refused)
            assertTrue("cloned" in backend.untrusted)

            sendText(socket, """{"t":"build","project":"cloned","trust":true}""")
            val started = readUntil(input) { "build.start" in it || "build.untrusted" in it }
            assertTrue("build.start" in started, started)
            assertTrue("cloned" !in backend.untrusted)
        }
    }

    @Test
    fun `a finished build is no longer reported as running`() {
        val cookie = pairedCookie()
        val auth = mapOf("Cookie" to cookie, "Origin" to origin)
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"done","template":"console","language":"C"}""".toByteArray()))
        // What the app is told each time the status changes.
        val reported = java.util.concurrent.CopyOnWriteArrayList<Boolean>()
        server.onStatusChanged = { reported += server.status.buildRunning }

        connect().use { socket ->
            val input = openSocket(socket, cookie)
            sendText(socket, """{"t":"build","project":"done"}""")
            val done = readUntil(input) { "build.done" in it }
            assertTrue("\"ok\":true" in done, done)

            // The build's last status change comes after build.done: it must not say "running",
            // or the app would show a build in progress until something else changes.
            val deadline = System.currentTimeMillis() + 5_000
            fun afterStart() = reported.drop(reported.indexOf(true) + 1)
            while (afterStart().isEmpty() && System.currentTimeMillis() < deadline) Thread.sleep(10)
            assertEquals(listOf(false), afterStart(), reported.toString())

            // A second build right after is accepted, not refused as "already running".
            sendText(socket, """{"t":"build","project":"done"}""")
            val again = readUntil(input) { "build.start" in it || "already running" in it }
            assertTrue("build.start" in again, again)
            readUntil(input) { "build.done" in it }
        }
    }

    @Test
    fun `build messages name their project and the build can be asked for again`() {
        val cookie = pairedCookie()
        val auth = mapOf("Cookie" to cookie, "Origin" to origin)
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"named","template":"console","language":"C"}""".toByteArray()))
        connect().use { socket ->
            val input = openSocket(socket, cookie)
            sendText(socket, """{"t":"build","project":"named"}""")
            val log = readUntil(input) { "build.log" in it }
            assertTrue("\"project\":\"named\"" in log, log)
            readUntil(input) { "build.done" in it }
        }
        // What a browser that lost its connection during the build asks for.
        assertEquals(200, status("GET", "/api/build", auth, ByteArray(0)))
    }

    @Test
    fun `an earlier build that ends late does not mark a newer one as finished`() {
        val cookie = pairedCookie()
        val auth = mapOf("Cookie" to cookie, "Origin" to origin)
        // A graphical project, so "run on the phone" goes through the backend's runOnDevice.
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"first","template":"sdl3","language":"C"}""".toByteArray()))
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"second","template":"console","language":"C"}""".toByteArray()))
        val runStarted = java.util.concurrent.CountDownLatch(1)
        val releaseRun = java.util.concurrent.CountDownLatch(1)
        val releaseSecond = kotlinx.coroutines.CompletableDeferred<Unit>()
        // The first build's job stays alive after build.done while it starts the program.
        backend.onDeviceRun = { project ->
            if (project.name == "first") {
                runStarted.countDown()
                releaseRun.await(10, java.util.concurrent.TimeUnit.SECONDS)
            }
        }
        backend.beforeBuildFinishes = { project -> if (project.name == "second") releaseSecond.await() }
        // The first job ends in the middle of the second build's start: the status callback runs
        // inside startBuild, once the second build counts as running.
        val secondRequested = java.util.concurrent.atomic.AtomicBoolean(false)
        server.onStatusChanged = {
            if (server.status.buildRunning && secondRequested.compareAndSet(true, false)) {
                releaseRun.countDown()
                Thread.sleep(300)
            }
        }

        connect().use { socket ->
            val input = openSocket(socket, cookie)
            sendText(socket, """{"t":"build","project":"first","run":true,"on":"phone"}""")
            readUntil(input) { "build.done" in it }
            assertTrue(runStarted.await(10, java.util.concurrent.TimeUnit.SECONDS))

            // A second build starts while the first job is still starting the program...
            secondRequested.set(true)
            sendText(socket, """{"t":"build","project":"second"}""")
            val started = readUntil(input) { "build.start" in it || "already running" in it }
            assertTrue("build.start" in started, started)

            // ...and the first job ending must not clear the second build's "running".
            readUntil(input) { "run.device" in it }
            Thread.sleep(200)
            assertTrue(server.status.buildRunning)
            sendText(socket, """{"t":"build","project":"second","id":7}""")
            val refused = readUntil(input) { "already running" in it || "build.start" in it }
            assertTrue("already running" in refused, refused)

            releaseSecond.complete(Unit)
            readUntil(input) { "build.done" in it }
        }
    }

    private fun createProjects(auth: Map<String, String>, template: String, vararg names: String) = names.forEach {
        assertEquals(201, status("POST", "/api/projects", auth, """{"name":"$it","template":"$template","language":"C"}""".toByteArray()))
    }

    private fun waitUntil(what: String, condition: () -> Boolean) {
        val deadline = System.currentTimeMillis() + 5_000
        while (!condition()) {
            assertTrue(System.currentTimeMillis() < deadline, "Timed out: $what")
            Thread.sleep(10)
        }
    }

    @Test
    fun `closing a project ends its graphical program, not another project's`() {
        val cookie = pairedCookie()
        createProjects(mapOf("Cookie" to cookie, "Origin" to origin), "sdl3", "game", "other")
        connect().use { socket ->
            val input = openSocket(socket, cookie)
            sendText(socket, """{"t":"build","project":"game","run":true}""")
            val started = readUntil(input) { "screen.start" in it }
            assertTrue("\"project\":\"game\"" in started, started)

            sendText(socket, """{"t":"project.close","project":"other","id":1}""")
            readUntil(input) { "\"id\":1" in it }
            assertFalse(backend.streams.single().stopped)

            sendText(socket, """{"t":"project.close","project":"game"}""")
            readUntil(input) { "screen.end" in it }
            assertTrue(backend.streams.single().stopped)
        }
    }

    @Test
    fun `closing a project ends its console programs and keeps its shells`() {
        val cookie = pairedCookie()
        val auth = mapOf("Cookie" to cookie, "Origin" to origin)
        createProjects(auth, "console", "tool", "other")
        backend.programTail = "exec sleep 60"
        assertEquals(201, status("POST", "/api/terminals", auth, """{"project":"tool"}""".toByteArray()))
        connect().use { socket ->
            val input = openSocket(socket, cookie)
            listOf("tool", "other").forEach { name ->
                sendText(socket, """{"t":"build","project":"$name","run":true}""")
                val started = readUntil(input) { "run.console" in it }
                assertTrue("\"project\":\"$name\"" in started, started)
            }
            val (shell, tool, other) = backend.ptys
            assertTrue(shell.running && tool.running && other.running)

            sendText(socket, """{"t":"project.close","project":"tool"}""")
            waitUntil("the program ends") { !tool.running }
            assertTrue(shell.running, "the shell keeps running")
            assertTrue(other.running, "another project's program keeps running")
        }
    }

    @Test
    fun `closing a project while it builds does not start its program afterwards`() {
        val cookie = pairedCookie()
        createProjects(mapOf("Cookie" to cookie, "Origin" to origin), "sdl3", "slow", "next")
        val release = kotlinx.coroutines.CompletableDeferred<Unit>()
        backend.beforeBuildFinishes = { project -> if (project.name == "slow") release.await() }
        connect().use { socket ->
            val input = openSocket(socket, cookie)
            sendText(socket, """{"t":"build","project":"slow","run":true}""")
            readUntil(input) { "build.start" in it }
            sendText(socket, """{"t":"project.close","project":"slow","id":1}""")
            readUntil(input) { "\"id\":1" in it }
            release.complete(Unit)
            readUntil(input) { "build.done" in it }

            // The next project's program is the first and only one to start.
            sendText(socket, """{"t":"build","project":"next","run":true}""")
            val started = readUntil(input) { "screen.start" in it }
            assertTrue("\"project\":\"next\"" in started, started)
            assertEquals(1, backend.streams.size)
        }
    }

    /** Upgrades [socket] to the main WebSocket and skips the response head. */
    private fun openSocket(socket: SSLSocket, cookie: String): DataInputStream {
        val key = Base64.getEncoder().encodeToString(ByteArray(16) { it.toByte() })
        socket.outputStream.write(
            ("GET /ws HTTP/1.1\r\nHost: $host\r\nOrigin: $origin\r\nCookie: $cookie\r\nUpgrade: websocket\r\n" +
                "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: $key\r\n\r\n").toByteArray(),
        )
        val input = DataInputStream(BufferedInputStream(socket.inputStream))
        assertTrue(readLine(input).contains("101"))
        while (readLine(input).isNotEmpty()) Unit
        return input
    }

    private fun sendText(socket: SSLSocket, text: String) {
        val payload = text.toByteArray()
        require(payload.size < 126)
        val mask = byteArrayOf(1, 2, 3, 4)
        val frame = byteArrayOf(0x81.toByte(), (0x80 or payload.size).toByte()) + mask +
            ByteArray(payload.size) { (payload[it].toInt() xor mask[it and 3].toInt()).toByte() }
        socket.outputStream.write(frame)
        socket.outputStream.flush()
    }

    /** Reads server text frames until one matches. */
    private fun readUntil(input: DataInputStream, match: (String) -> Boolean): String {
        repeat(50) {
            val b0 = input.readUnsignedByte()
            var length = (input.readUnsignedByte() and 0x7F).toLong()
            if (length == 126L) length = input.readUnsignedShort().toLong() else if (length == 127L) length = input.readLong()
            val payload = ByteArray(length.toInt()).also(input::readFully)
            if (b0 and 0x0F == 1) {
                val text = String(payload)
                if (match(text)) return text
            }
        }
        error("No matching message")
    }
}
