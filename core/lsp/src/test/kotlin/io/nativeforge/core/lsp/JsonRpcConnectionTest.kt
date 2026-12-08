package io.nativeforge.core.lsp

import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

class JsonRpcConnectionTest {

    private fun connection(bytes: ByteArray) = JsonRpcConnection(ByteArrayInputStream(bytes), ByteArrayOutputStream())

    @Test
    fun `reads a framed message`() {
        val body = """{"jsonrpc":"2.0","method":"x"}"""
        val message = connection("Content-Length: ${body.length}\r\n\r\n$body".toByteArray()).readMessage()!!
        assertEquals("\"x\"", message["method"].toString())
    }

    @Test
    fun `a corrupt header never makes it allocate a huge buffer`() {
        assertFailsWith<IOException> { connection("Content-Length: 2000000000\r\n\r\n".toByteArray()).readMessage() }
        assertFailsWith<IOException> { connection(ByteArray(100_000) { 'a'.code.toByte() }).readMessage() }
    }

    @Test
    fun `a failing close listener does not escape the reader thread`() {
        val escaped = CountDownLatch(1)
        val closed = CountDownLatch(1)
        val previous = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { _, _ -> escaped.countDown() }
        try {
            val connection = connection(ByteArray(0))
            connection.onClosed = {
                closed.countDown()
                throw IllegalStateException("listener bug")
            }
            connection.start()
            assertTrue(closed.await(5, TimeUnit.SECONDS))
            assertTrue(!escaped.await(300, TimeUnit.MILLISECONDS), "the exception reached the thread's handler")
        } finally {
            Thread.setDefaultUncaughtExceptionHandler(previous)
        }
    }
}
