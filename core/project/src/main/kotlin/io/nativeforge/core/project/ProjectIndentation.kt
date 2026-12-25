package io.nativeforge.core.project

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.project.search.ProjectSearch
import java.io.File
import java.io.IOException
import java.nio.ByteBuffer

/**
 * Gives a project's source files the tab width from Settings. Only code: in documents, data and
 * YAML the spaces at the start of a line can be part of the content.
 */
object ProjectIndentation {
    private val EXTENSIONS = setOf(
        "c", "cc", "cpp", "cxx", "h", "hh", "hpp", "hxx", "inl", "ipp", "tpp", "m", "mm",
        "vert", "frag", "geom", "comp", "glsl", "hlsl",
        "py", "pyx", "pxd", "pxi", "lua", "js", "slint", "cmake", "build",
    )
    private val NAMES = setOf("CMakeLists.txt")

    fun isSource(fileName: String): Boolean =
        fileName in NAMES || fileName.substringAfterLast('.', "").lowercase() in EXTENSIONS

    /** The source files of the project in [root], without its build folder. */
    fun sourceFiles(root: File): List<File> = ProjectSearch.searchableFiles(root).filter { isSource(it.name) }

    /** Files that [convert] rewrote, and those it left as they were because it could not. */
    data class Conversion(val changed: Int = 0, val failed: Int = 0)

    /**
     * Rewrites the source files of the project in [root] with [width] spaces per step.
     * [checkCancelled] is called before each file and may throw to stop.
     */
    fun convert(root: File, width: Int, checkCancelled: () -> Unit = {}): Conversion {
        var changed = 0
        var failed = 0
        for (file in sourceFiles(root)) {
            checkCancelled()
            try {
                if (convertFile(file, width) != null) changed++
            } catch (_: IOException) {
                failed++
            }
        }
        return Conversion(changed, failed)
    }

    /**
     * Rewrites [file] with [width] spaces per step and returns its new text, or null when there
     * was nothing to change. Throws an [IOException] when it cannot be read or written, also for
     * text that is not UTF-8: written back, its accents would be lost.
     */
    fun convertFile(file: File, width: Int): String? {
        val text = Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(file.readBytes())).toString()
        return Indent.reindent(text, width)?.also { SafeFiles.writeTextAtomically(file, it) }
    }

    /** [files] (path to text) of a new project, with the source files indented by [width] spaces. */
    fun apply(files: Map<String, String>, width: Int): Map<String, String> = files.mapValues { (path, text) ->
        if (isSource(path.substringAfterLast('/'))) Indent.reindent(text, width) ?: text else text
    }
}
