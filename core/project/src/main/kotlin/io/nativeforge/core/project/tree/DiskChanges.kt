package io.nativeforge.core.project.tree

import java.io.File
import java.util.concurrent.ConcurrentHashMap

/** What a file on disk looked like: enough to notice that something else rewrote it. */
data class FileStamp(val lastModified: Long, val length: Long) {
    companion object {
        /** [file]'s stamp, or null when it is not a regular file (missing, a folder). */
        fun of(file: File): FileStamp? = if (file.isFile) FileStamp(file.lastModified(), file.length()) else null
    }
}

/**
 * Notices open files that something other than the editor changed: a command in the terminal,
 * a program the user ran, a code generator, the remote IDE. Without it the editor kept showing
 * the old text and the next save silently put it back over the new one.
 *
 * The editor [remember]s each file when it reads or writes it; [check] (when the IDE comes back
 * to the front) lists the files whose stamp changed since. Thread safe.
 */
class DiskChanges {

    /** Files to re-read ([reload], no unsaved edits) and files with unsaved edits that changed on disk too ([conflicts]). */
    data class Result(val reload: List<String> = emptyList(), val conflicts: List<String> = emptyList())

    private val stamps = ConcurrentHashMap<String, FileStamp>()

    /** Records [path] as the editor has it now (just read or just saved). */
    fun remember(path: String) {
        FileStamp.of(File(path))?.let { stamps[path] = it } ?: stamps.remove(path)
    }

    fun forget(path: String) {
        stamps.remove(path)
    }

    /** The file or folder [from] was renamed to [to]. */
    fun moved(from: String, to: String) {
        for (path in stamps.keys.toList()) {
            val target = ProjectFiles.remap(path, from, to)
            if (target != path) stamps.remove(path)?.let { stamps[target] = it }
        }
    }

    /**
     * Files changed on disk since they were remembered. [dirty] files (unsaved edits) are
     * [Result.conflicts]: they keep the editor's text and are reported once, not on every check.
     * Deleted files are left to the explorer.
     */
    fun check(dirty: Set<String>): Result {
        val reload = mutableListOf<String>()
        val conflicts = mutableListOf<String>()
        for ((path, known) in stamps.entries.sortedBy { it.key }) {
            val now = FileStamp.of(File(path)) ?: continue
            if (now == known) continue
            if (path in dirty) {
                conflicts += path
                stamps[path] = now
            } else {
                reload += path
            }
        }
        return Result(reload, conflicts)
    }
}
