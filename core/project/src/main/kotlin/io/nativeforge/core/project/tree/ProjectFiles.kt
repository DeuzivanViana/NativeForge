package io.nativeforge.core.project.tree

import io.nativeforge.core.common.SafeFiles
import java.io.File

/**
 * Path rules the workspace applies to a project's files: where a new file may go, which paths
 * point outside the project, how open paths follow a rename. Pure functions over [File]s, so the
 * screens stay free of path arithmetic and the rules are tested once.
 */
object ProjectFiles {

    /** Larger files stay closed in the editor (from 1 MB it highlights less, see the editor's HighlightMode). */
    const val MAX_EDITABLE_BYTES = 16L * 1024 * 1024

    /**
     * Where a new file or folder named [relativePath] goes under [root], or null when the name is
     * empty, leaves the project (`..`, a link) or points into `.git`.
     */
    fun newEntry(root: File, relativePath: String): File? {
        val cleaned = relativePath.trim().trimStart('/')
        if (cleaned.isEmpty()) return null
        val file = File(root, cleaned)
        val base = root.canonicalPath
        val canonical = file.canonicalPath
        return file.takeIf { canonical.startsWith(base + File.separator) && "/.git/" !in "$canonical/".removePrefix(base) }
    }

    /** True when [file] is under [root] by path (links not resolved). */
    fun contains(root: File, file: File): Boolean = file.absolutePath.startsWith(root.absolutePath + File.separator)

    /** True for a path inside [root] that really points elsewhere, through a symbolic link. */
    fun escapesThroughLink(root: File, file: File): Boolean {
        if (!contains(root, file)) return false
        return SafeFiles.resolveInside(root, file.relativeTo(root).path) == null
    }

    /** A valid new name for a file or folder renamed in place: one path segment. */
    fun isValidName(name: String): Boolean = name.isNotEmpty() && '/' !in name && name != "." && name != ".."

    /** The folders above [relativePath]: `a/b/c` gives `a` and `a/b`. */
    fun parents(relativePath: String): List<String> {
        val parts = relativePath.split('/')
        return (1 until parts.size).map { parts.take(it).joinToString("/") }
    }

    /** True when [path] is [prefix] itself or lies inside the folder [prefix]. */
    fun isAtOrUnder(path: String, prefix: String): Boolean = path == prefix || path.startsWith("$prefix/")

    /** [path] after the file or folder [from] was renamed to [to]; other paths are returned as they are. */
    fun remap(path: String, from: String, to: String): String = when {
        path == from -> to
        path.startsWith("$from/") -> to + path.removePrefix(from)
        else -> path
    }

    /** True when the first 8 KB of [file] hold a NUL byte, the usual sign of a binary file. */
    fun looksBinary(file: File): Boolean = file.inputStream().use { input ->
        val buffer = ByteArray(8192)
        val read = input.read(buffer)
        (0 until maxOf(read, 0)).any { buffer[it] == 0.toByte() }
    }

    /**
     * The file opened with a project: the first `main.*` under [sourceDirectory], else its first
     * file. Linked folders are not entered: a link to `.` or to a big folder elsewhere would make
     * opening the project walk forever.
     */
    fun defaultSourceFile(sourceDirectory: File): File? {
        fun files() = sourceDirectory.walkTopDown()
            .onEnter { it == sourceDirectory || !SafeFiles.isSymlink(it) }
            .filter { it.isFile && !SafeFiles.isSymlink(it) }
        return files().firstOrNull { it.nameWithoutExtension == "main" } ?: files().firstOrNull()
    }
}
