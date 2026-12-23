package io.nativeforge.core.remote.http

import java.io.OutputStream
import java.net.Socket
import java.util.concurrent.atomic.AtomicBoolean

/**
 * One accepted socket with a deadline on what it is doing. Java sockets have a read timeout but
 * no write timeout, and a read timeout starts again with every byte: a peer that stops reading
 * blocks a write forever, and one that trickles its TLS handshake holds a connection for as long
 * as it likes. The server's watchdog calls [abort] on connections that are [isOverdue].
 */
internal class GuardedConnection(val socket: Socket, private val writeTimeoutMillis: Int) {
    /** [System.nanoTime] by which the current step must be over, when [timed]. */
    @Volatile private var deadline = 0L
    @Volatile private var timed = false

    /** [System.nanoTime] by which the socket must be closed, once it is closing. */
    @Volatile private var closeBy: Long? = null
    private val aborted = AtomicBoolean()

    /** Runs [block], which must finish within [millis] or the socket is closed under it. */
    inline fun <T> within(millis: Int, block: () -> T): T {
        begin(millis)
        try {
            return block()
        } finally {
            end()
        }
    }

    fun begin(millis: Int) {
        deadline = System.nanoTime() + millis * 1_000_000L
        timed = true
    }

    fun end() {
        timed = false
    }

    /** The connection is ending: what is left (a close frame, the TLS goodbye) gets [CLOSING_MILLIS]. */
    fun closing() {
        if (closeBy == null) closeBy = System.nanoTime() + CLOSING_MILLIS * 1_000_000L
    }

    /** Ends the connection the normal way, but in bounded time. */
    fun close() {
        closing()
        runCatching { socket.close() }
    }

    /** True when the current step, or closing, takes too long and nobody has cut the connection yet. */
    val isOverdue: Boolean
        get() {
            if (aborted.get()) return false
            val now = System.nanoTime()
            return timed && now - deadline > 0 || closeBy?.let { now - it > 0 } == true
        }

    /**
     * Closes the socket without waiting for the peer or for a thread blocked in a write, which
     * then fails. An SSLSocket's plain close() waits for that write in order to say goodbye first;
     * with a linger time of 0 it does not.
     */
    fun abort() {
        if (!aborted.compareAndSet(false, true)) return
        runCatching { socket.setSoLinger(true, 0) }
        runCatching { socket.close() }
    }

    /** The socket's output, whose writes must make progress every [writeTimeoutMillis]. */
    fun output(): OutputStream {
        val raw = socket.getOutputStream()
        return object : OutputStream() {
            override fun write(b: Int) = within(writeTimeoutMillis) { raw.write(b) }

            // In pieces, so that a big answer on a slow link counts as progress.
            override fun write(data: ByteArray, offset: Int, length: Int) {
                var done = 0
                while (done < length) {
                    val n = minOf(CHUNK_BYTES, length - done)
                    within(writeTimeoutMillis) { raw.write(data, offset + done, n) }
                    done += n
                }
            }

            override fun flush() = within(writeTimeoutMillis) { raw.flush() }
        }
    }

    companion object {
        const val CLOSING_MILLIS = 1_000
        private const val CHUNK_BYTES = 16 * 1024
    }
}
