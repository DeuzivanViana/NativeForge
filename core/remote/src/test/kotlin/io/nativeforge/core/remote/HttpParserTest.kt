package io.nativeforge.core.remote

import io.nativeforge.core.remote.http.HttpParser
import io.nativeforge.core.remote.http.HttpProtocolException
import io.nativeforge.core.remote.http.WebSocket
import java.io.ByteArrayInputStream
import java.net.InetAddress
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull
import kotlin.test.assertTrue

class HttpParserTest {
    private val local = InetAddress.getLoopbackAddress()

    private fun parse(raw: String, maxBody: Int = 1024) =
        HttpParser.read(ByteArrayInputStream(raw.toByteArray(Charsets.ISO_8859_1)), local, 4096, maxBody)

    @Test
    fun `parses method, decoded path, query, headers, cookies and body`() {
        val request = parse(
            "PUT /api/file%20x?project=a+b&path=src%2Fmain.c HTTP/1.1\r\nHost: 192.168.0.2:8443\r\n" +
                "Cookie: a=1; __Host-nf_session=tok\r\nContent-Length: 5\r\n\r\nhello",
        )!!
        assertEquals("PUT", request.method)
        assertEquals("/api/file x", request.path)
        assertEquals("a b", request.query["project"])
        assertEquals("src/main.c", request.query["path"])
        assertEquals("192.168.0.2:8443", request.header("Host"))
        assertEquals("tok", request.cookie("__Host-nf_session"))
        assertEquals("hello", request.bodyText())
    }

    @Test
    fun `plus in a path stays a plus`() {
        assertEquals("/a+b", parse("GET /a+b HTTP/1.1\r\nHost: x\r\n\r\n")!!.path)
    }

    @Test
    fun `returns null at a clean end of stream`() {
        assertNull(parse(""))
    }

    @Test
    fun `refuses smuggling and oversized requests`() {
        fun status(raw: String) = assertFailsWith<HttpProtocolException> { parse(raw) }.status
        assertEquals(400, status("GET / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab"))
        assertEquals(400, status("GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n"))
        assertEquals(411, status("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n"))
        assertEquals(413, status("POST / HTTP/1.1\r\nContent-Length: 999999\r\n\r\n"))
        assertEquals(431, status("GET / HTTP/1.1\r\nX: ${"a".repeat(5000)}\r\n\r\n"))
        assertEquals(400, status("GET http://evil/ HTTP/1.1\r\n\r\n"))
        assertEquals(405, status("TRACE / HTTP/1.1\r\n\r\n"))
        assertEquals(400, status("GET /%00 HTTP/1.1\r\n\r\n"))
    }

    @Test
    fun `websocket handshake key follows RFC 6455`() {
        assertEquals("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", WebSocket.acceptKey("dGhlIHNhbXBsZSBub25jZQ=="))
        assertTrue(WebSocket.isValidKey("dGhlIHNhbXBsZSBub25jZQ=="))
        assertTrue(!WebSocket.isValidKey("short"))
    }

    /** Gives one byte per read and moves [time] on by [step] ms per byte, like a client trickling a request. */
    private class Trickle(raw: String, private val time: LongArray, private val step: Long) : java.io.InputStream() {
        private val bytes = raw.toByteArray(Charsets.ISO_8859_1)
        private var position = 0
        override fun read(): Int = if (position < bytes.size) { time[0] += step; bytes[position++].toInt() and 0xFF } else -1
        override fun read(b: ByteArray, off: Int, len: Int): Int {
            if (len == 0) return 0
            val c = read()
            if (c < 0) return -1
            b[off] = c.toByte()
            return 1
        }
    }

    @Test
    fun `a small body trickled one byte at a time runs into the head deadline`() {
        val head = "POST /api/pair HTTP/1.1\r\nHost: x\r\nContent-Length: 1000\r\n\r\n"
        val time = LongArray(1)
        assertFailsWith<java.net.SocketTimeoutException> {
            HttpParser.read(Trickle(head + "a".repeat(1000), time, step = 100), local, 4096, { 64 * 1024 }, headDeadlineMillis = 20_000, clock = { time[0] })
        }
        // The same request at a normal pace is read.
        time[0] = 0
        val request = HttpParser.read(Trickle(head + "a".repeat(1000), time, step = 1), local, 4096, { 64 * 1024 }, headDeadlineMillis = 20_000, clock = { time[0] })
        assertEquals(1000, request!!.body.size)
    }
}
