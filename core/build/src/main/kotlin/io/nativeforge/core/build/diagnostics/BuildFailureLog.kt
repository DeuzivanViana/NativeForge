package io.nativeforge.core.build.diagnostics

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.common.process.OutputStream
import java.io.File

/**
 * Collects what went wrong in a build that runs without the workspace's log (exports), so
 * the user sees every error and not only clang's last line ("linker command failed with
 * exit code 1"), which says nothing about the cause.
 *
 * Errors are kept in order without repeats. A long list of undefined symbols, the usual
 * link failure, is summed up in one line. When no line was recognized as an error, the
 * last lines of the error output are shown instead.
 */
class BuildFailureLog(private val maxLines: Int = 30, private val tailLines: Int = 20) {

    private val errors = LinkedHashSet<String>()
    private val undefined = LinkedHashSet<String>()
    private val tail = ArrayDeque<String>()

    /** Undefined symbols reported by the linker, in order. */
    val undefinedSymbols: List<String> get() = undefined.toList()

    fun add(event: BuildEvent) {
        when (event) {
            is BuildEvent.DiagnosticReported -> if (event.diagnostic.severity == Severity.ERROR) addError(event.diagnostic)
            is BuildEvent.Output -> if (event.stream == OutputStream.STDERR && event.line.isNotBlank()) {
                tail.addLast(event.line.trimEnd())
                if (tail.size > tailLines) tail.removeFirst()
            }
            else -> Unit
        }
    }

    private fun addError(d: Diagnostic) {
        UNDEFINED.find(d.message)?.let { match ->
            undefined += match.groupValues[1]
            return
        }
        val where = listOfNotNull(d.file?.let { File(it).name }, d.line?.toString()).joinToString(":")
        errors += if (where.isEmpty()) d.message else "$where: ${d.message}"
    }

    /** The message to show: errors (or the end of the error output), at most [maxLines] lines. */
    fun summary(): String {
        val lines = mutableListOf<String>()
        if (undefined.isNotEmpty()) {
            val shown = undefined.take(UNDEFINED_SHOWN)
            val more = undefined.size - shown.size
            lines += (if (undefined.size == 1) "undefined symbol: " else "undefined symbols: ") +
                shown.joinToString(", ") + if (more > 0) " and $more more" else ""
        }
        // clang's own "linker command failed" adds nothing when the linker said why.
        val useful = if (lines.isNotEmpty() || errors.size > 1) errors.filterNot { LINKER_FAILED.containsMatchIn(it) } else errors.toList()
        lines += useful
        if (lines.isEmpty()) lines += tail
        if (lines.size <= maxLines) return lines.joinToString("\n")
        return (lines.take(maxLines) + "… and ${lines.size - maxLines} more lines").joinToString("\n")
    }

    private companion object {
        const val UNDEFINED_SHOWN = 8
        /** lld: `undefined symbol: initscr`, with or without the object file before it. */
        val UNDEFINED = Regex("""undefined symbol: (.+)$""")
        val LINKER_FAILED = Regex("""linker command failed with exit code""")
    }
}
