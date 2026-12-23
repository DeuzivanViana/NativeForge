package io.nativeforge.core.project

import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.project.search.ProjectSearch
import java.io.File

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

    /** [files] (path to text) of a new project, with the source files indented by [width] spaces. */
    fun apply(files: Map<String, String>, width: Int): Map<String, String> = files.mapValues { (path, text) ->
        if (isSource(path.substringAfterLast('/'))) Indent.reindent(text, width) ?: text else text
    }
}
