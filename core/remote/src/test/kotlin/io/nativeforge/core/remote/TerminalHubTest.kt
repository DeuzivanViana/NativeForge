package io.nativeforge.core.remote

import java.io.InputStream
import java.io.OutputStream
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread
import kotlin.test.Test
import kotlin.test.assertTrue

class TerminalHubTest {
    private object EndedPty : Pty {
        override val output: InputStream = InputStream.nullInputStream()
        override val input: OutputStream = OutputStream.nullOutputStream()
        override fun resize(rows: Int, columns: Int) {}
        override fun waitFor() = 0
        override fun close() {}
    }

    @Test
    fun `terminals can be listed while the only one closes`() {
        val hub = TerminalHub({ _, _, _ -> EndedPty }, SilentLogger)
        val command = PtyCommand("/bin/true", emptyList(), "/", emptyMap())
        val done = AtomicBoolean()
        val opener = thread {
            repeat(5_000) { hub.close(hub.open(command, "t", 24, 80).id) }
            done.set(true)
        }
        try {
            while (!done.get()) hub.list()
        } finally {
            opener.join()
        }
        assertTrue(hub.list().isEmpty())
    }
}
