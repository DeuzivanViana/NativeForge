package io.nativeforge.core.common

import io.nativeforge.core.common.process.BoundedLineReader
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessEvent
import io.nativeforge.core.common.process.ProcessSpec
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import java.io.File
import java.io.StringReader
import java.util.concurrent.TimeUnit
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class BoundedLineReaderTest {

    private fun lines(text: String, max: Int = 1024): List<String> {
        val reader = BoundedLineReader(StringReader(text), max)
        return generateSequence { reader.readLine() }.toList()
    }

    @Test
    fun `splits lines like BufferedReader`() {
        assertEquals(listOf("a", "b", "", "c", "d"), lines("a\nb\r\n\rc\nd"))
        assertEquals(listOf("x"), lines("x\n"))
        assertEquals(emptyList(), lines(""))
    }

    @Test
    fun `a CR LF split across buffer refills is one line end`() {
        val text = "a".repeat(8191) + "\r\n" + "b"
        assertEquals(listOf("a".repeat(8191), "b"), lines(text, 100_000))
    }

    @Test
    fun `endless lines come back in bounded pieces`() {
        val result = lines("z".repeat(10_000) + "\nend", max = 4096)
        assertEquals(listOf(4096, 4096, 1808, 3), result.map { it.length })
        assertTrue(result.all { it.length <= 4096 })
    }

    @Test
    fun `returns null at the end`() {
        val reader = BoundedLineReader(StringReader("one"), 10)
        assertEquals("one", reader.readLine())
        assertNull(reader.readLine())
    }

    @Test
    fun `a process printing one huge line does not build one huge string`() = runBlocking<Unit> {
        val spec = ProcessSpec(listOf("sh", "-c", "head -c 200000 /dev/zero | tr '\\0' x; echo; echo done"), File("."))
        val events = JvmProcessRunner().run(spec).toList()
        val outputs = events.filterIsInstance<ProcessEvent.Output>().filter { it.stream == OutputStream.STDOUT }
        assertTrue(outputs.all { it.line.length <= BoundedLineReader.DEFAULT_MAX_LENGTH })
        assertEquals(200_000, outputs.dropLast(1).sumOf { it.line.length })
        assertEquals("done", outputs.last().line)
    }

    @Test
    fun `stop asks politely, then kills what ignores it`() {
        val polite = ProcessBuilder("sh", "-c", "trap 'exit 7' TERM; while :; do sleep 0.05; done").start()
        val stubborn = ProcessBuilder("sh", "-c", "trap '' TERM; while :; do sleep 0.05; done").start()
        Thread.sleep(300) // let the shells install their traps
        JvmProcessRunner.stop(polite, graceMillis = 5_000)
        JvmProcessRunner.stop(stubborn, graceMillis = 300)
        assertTrue(polite.waitFor(5, TimeUnit.SECONDS))
        assertEquals(7, polite.exitValue())
        assertTrue(stubborn.waitFor(5, TimeUnit.SECONDS))
        assertFalse(stubborn.isAlive)
    }
}
