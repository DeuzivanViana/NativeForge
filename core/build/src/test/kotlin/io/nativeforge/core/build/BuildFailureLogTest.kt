package io.nativeforge.core.build

import io.nativeforge.core.build.diagnostics.BuildFailureLog
import io.nativeforge.core.build.diagnostics.ToolchainDiagnosticParser
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.common.process.OutputStream
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class BuildFailureLogTest {

    private val parser = ToolchainDiagnosticParser()

    /** Feeds stderr lines as the build executor does: output, plus a diagnostic when one parses. */
    private fun log(vararg lines: String) = BuildFailureLog(maxLines = 6).apply {
        lines.forEach { line ->
            add(BuildEvent.Output(OutputStream.STDERR, line))
            parser.parse(line)?.let { add(BuildEvent.DiagnosticReported(it)) }
        }
    }

    @Test
    fun `undefined symbols are summed up and clang's last line is dropped`() {
        val symbols = listOf("initscr", "cbreak", "noecho", "curs_set", "keypad", "mousemask", "wtimeout", "has_colors", "start_color", "init_pair")
        val log = log(
            *symbols.map { "/data/files/usr/bin/wasm-ld: error: obj/main.c.o: undefined symbol: $it" }.toTypedArray(),
            "clang: error: linker command failed with exit code 1 (use -v to see invocation)",
        )
        assertEquals(symbols, log.undefinedSymbols)
        assertEquals(
            "undefined symbols: initscr, cbreak, noecho, curs_set, keypad, mousemask, wtimeout, has_colors and 2 more",
            log.summary(),
        )
    }

    @Test
    fun `other linker errors are shown in full`() {
        val log = log(
            "wasm-ld: error: unable to find library -lfoo",
            "clang: error: linker command failed with exit code 1 (use -v to see invocation)",
        )
        assertEquals("unable to find library -lfoo", log.summary())
    }

    @Test
    fun `compile errors keep their file and line, without repeats`() {
        val log = log(
            "/p/src/main.c:3:5: error: use of undeclared identifier 'x'",
            "    3 |     x = 1;",
            "/p/src/main.c:3:5: error: use of undeclared identifier 'x'",
            "/p/src/util.c:9:1: error: expected ';'",
        )
        assertEquals("main.c:3: use of undeclared identifier 'x'\nutil.c:9: expected ';'", log.summary())
    }

    @Test
    fun `without recognized errors the end of the error output is shown`() {
        val log = log("something odd happened", "Killed")
        assertEquals("something odd happened\nKilled", log.summary())
    }

    @Test
    fun `long lists are cut`() {
        val log = log(*(1..10).map { "/p/a.c:$it:1: error: bad $it" }.toTypedArray())
        val lines = log.summary().lines()
        assertEquals(7, lines.size)
        assertTrue(lines.last().startsWith("… and 4 more lines"))
    }
}
