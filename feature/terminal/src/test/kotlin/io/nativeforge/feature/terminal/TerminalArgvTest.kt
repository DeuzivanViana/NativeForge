package io.nativeforge.feature.terminal

import kotlin.test.Test
import kotlin.test.assertEquals

class TerminalArgvTest {
    @Test
    fun `a program gets its full path as argv0`() {
        // An embedded Python (Cython --embed) derives sys.executable from argv[0]. A bare name
        // makes it empty, and CPython on Android then sends print() output to logcat.
        val request = ConsoleRequest(
            title = "mandelbrot",
            workingDirectory = "/data/user/0/io.nativeforge/files/projects/m",
            executable = "/data/user/0/io.nativeforge/files/projects/m/build/debug-meson/mandelbrot",
            arguments = listOf("--size", "40"),
        )

        assertEquals(
            listOf("/data/user/0/io.nativeforge/files/projects/m/build/debug-meson/mandelbrot", "--size", "40"),
            TerminalSessionFactory.argv(request).toList(),
        )
    }

    @Test
    fun `the interactive shell keeps its bare name as argv0`() {
        val request = ConsoleRequest(title = "Shell", workingDirectory = "/tmp", shell = "/system/bin/sh")

        assertEquals(listOf("sh"), TerminalSessionFactory.argv(request).toList())
    }
}
