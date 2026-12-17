package io.nativeforge.core.build.diagnostics

/** Turns raw tool output lines into [Diagnostic]s. Never throws: any program can print during a build. */
fun interface DiagnosticParser {
    fun parse(line: String): Diagnostic?
}

/**
 * Understands clang, lld and CMake output formats, and the two-line format of tools written in
 * Rust such as the Slint compiler (`error: message`, then `   --> file:line:column`).
 * Lines must arrive in order, one step at a time (as [io.nativeforge.core.build.BuildExecutor] does).
 */
class ToolchainDiagnosticParser : DiagnosticParser {

    /** The `error: ...` line waiting for its `-->` location line. */
    private var pending: Pair<Severity, String>? = null

    override fun parse(line: String): Diagnostic? {
        RUST_LOCATION.matchEntire(line)?.let { m ->
            val (severity, message) = pending ?: return null
            pending = null
            val (file, lineNo, column) = m.destructured
            return Diagnostic(severity, message, file, lineNo.toIntOrNull(), column.toIntOrNull())
        }
        RUST_HEADER.matchEntire(line)?.let { m ->
            pending = severity(m.groupValues[1]) to m.groupValues[2]
            return null
        }
        if (line.isNotBlank() && !line.trimStart().startsWith("|")) pending = null
        CLANG.matchEntire(line)?.let { m ->
            val (file, lineNo, column, severity, message) = m.destructured
            return Diagnostic(severity(severity), message, file, lineNo.toIntOrNull(), column.toIntOrNull())
        }
        LINKER.matchEntire(line)?.let { m ->
            val (severity, message) = m.destructured
            return Diagnostic(severity(severity), message)
        }
        CMAKE.matchEntire(line)?.let { m ->
            val (severity, file, lineNo) = m.destructured
            return Diagnostic(severity(severity), "CMake ${severity.lowercase()}", file, lineNo.toIntOrNull())
        }
        return null
    }

    private fun severity(text: String): Severity = when (text.lowercase()) {
        "error", "fatal error" -> Severity.ERROR
        "warning" -> Severity.WARNING
        else -> Severity.NOTE
    }

    private companion object {
        /** `src/main.c:12:5: error: use of undeclared identifier 'x'` */
        val CLANG = Regex("""^(.+?):(\d+):(?:(\d+):)?\s+(fatal error|error|warning|note|remark):\s+(.*)$""")

        /** `ld.lld: error: undefined symbol: foo`, `wasm-ld: error: main.o: undefined symbol: initscr` */
        val LINKER = Regex("""^(?:.*/)?(?:ld\.lld|ld|lld|wasm-ld|clang(?:\+\+)?)(?:-\d+)?:\s+(error|warning):\s+(.*)$""")

        /** `error: Unknown property foo` from the Slint compiler; `info:` lines are skipped. */
        val RUST_HEADER = Regex("""^(error|warning): (.+)$""")

        /** `   --> /p/src/app.slint:12:5`, the location under [RUST_HEADER]. */
        val RUST_LOCATION = Regex("""^\s+--> (.+?):(\d+):(\d+)$""")

        /** `CMake Error at CMakeLists.txt:7 (add_executable):` */
        val CMAKE = Regex("""^CMake (Error|Warning)(?: \(dev\))? at (.+?):(\d+)(?: \(.*\))?:?$""")
    }
}
