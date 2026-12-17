package io.nativeforge.core.build

import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.build.diagnostics.Severity
import io.nativeforge.core.build.diagnostics.ToolchainDiagnosticParser
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class DiagnosticParserTest {
    private val parser = ToolchainDiagnosticParser()

    @Test
    fun `parses clang errors and warnings`() {
        assertEquals(
            Diagnostic(Severity.ERROR, "use of undeclared identifier 'x'", "src/main.c", 12, 5),
            parser.parse("src/main.c:12:5: error: use of undeclared identifier 'x'"),
        )
        assertEquals(
            Diagnostic(Severity.WARNING, "unused variable 'y' [-Wunused-variable]", "/p/src/a b.cpp", 3, 9),
            parser.parse("/p/src/a b.cpp:3:9: warning: unused variable 'y' [-Wunused-variable]"),
        )
        assertEquals(Severity.ERROR, parser.parse("main.cpp:1:10: fatal error: 'SDL.h' file not found")?.severity)
    }

    @Test
    fun `parses the slint compiler's two line errors`() {
        val lines = listOf(
            "info: Property 'width' is set to its default value, its binding can be removed",
            "   --> /p/src/app.slint:3:5",
            "error: Unknown property colour in Text",
            "   --> /p/src/app.slint:12:9",
            "    |",
            "12 |         colour: red;",
        )
        assertEquals(
            listOf(Diagnostic(Severity.ERROR, "Unknown property colour in Text", "/p/src/app.slint", 12, 9)),
            lines.mapNotNull(parser::parse),
        )
        // A location line without a message before it is not a diagnostic.
        assertNull(parser.parse("   --> /p/src/app.slint:1:1"))
    }

    @Test
    fun `parses linker and cmake messages`() {
        assertEquals(
            Diagnostic(Severity.ERROR, "undefined symbol: foo"),
            parser.parse("ld.lld: error: undefined symbol: foo"),
        )
        assertEquals(
            Diagnostic(Severity.ERROR, "obj/main.c.o: undefined symbol: initscr"),
            parser.parse("/data/user/0/io.github.deuzivanviana.nativeforge/files/usr/bin/wasm-ld: error: obj/main.c.o: undefined symbol: initscr"),
        )
        assertEquals(Severity.ERROR, parser.parse("wasm-ld-18: error: unable to find library -lncursesw")?.severity)
        val cmake = parser.parse("CMake Error at CMakeLists.txt:7 (add_executable):")
        assertEquals("CMakeLists.txt", cmake?.file)
        assertEquals(7, cmake?.line)
    }

    @Test
    fun `ignores ordinary output`() {
        assertNull(parser.parse("[2/3] Building CXX object CMakeFiles/main.dir/src/main.cpp.o"))
        assertNull(parser.parse("    int x = 3;"))
    }

    @Test
    fun `a line number too big for an Int does not throw`() {
        // A test or script printing such a line during a build ended the build with an exception.
        val d = parser.parse("src/main.c:99999999999:5: error: oops")
        assertEquals(Diagnostic(Severity.ERROR, "oops", "src/main.c", null, 5), d)
        assertEquals(null, parser.parse("CMake Error at CMakeLists.txt:99999999999:")?.line)
        parser.parse("error: big")
        assertEquals(null, parser.parse("   --> /p/a.slint:3:99999999999")?.column)
    }
}
