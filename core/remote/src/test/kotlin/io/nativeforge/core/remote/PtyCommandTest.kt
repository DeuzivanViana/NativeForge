package io.nativeforge.core.remote

import kotlin.test.Test
import kotlin.test.assertEquals

class PtyCommandTest {
    @Test
    fun `argv0 is the full executable path`() {
        // An embedded Python (Cython --embed) derives sys.executable from argv[0]. A bare name
        // makes it empty, and CPython on Android then sends print() output to logcat.
        val command = PtyCommand(
            executable = "/data/user/0/io.nativeforge/files/run/mandelbrot",
            arguments = listOf("-v"),
            workingDirectory = "/tmp",
            environment = emptyMap(),
        )

        assertEquals(listOf("/data/user/0/io.nativeforge/files/run/mandelbrot", "-v"), command.argv())
    }
}
