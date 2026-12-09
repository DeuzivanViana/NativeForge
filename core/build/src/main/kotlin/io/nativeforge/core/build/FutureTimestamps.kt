package io.nativeforge.core.build

import io.nativeforge.core.project.SourceArchive
import io.nativeforge.core.project.model.SourceFiles
import java.io.File

/**
 * Moves project files dated in the future back to the current time before a build.
 *
 * A `.zip` stores times as local wall-clock time without a time zone. Extracted on a phone
 * whose zone is behind the zone the archive was made in, every file lands hours in the future.
 * Make and Ninja then see sources newer than anything they write: Ninja stops with "manifest
 * 'build.ninja' still dirty after 100 tries" (CMake regenerates the build forever), and Make
 * rebuilds everything on every run. Setting those files to "now" changes nothing but the date.
 */
object FutureTimestamps {

    /** How far ahead a file may be before it counts (clock adjustments, FAT's 2-second steps). */
    const val TOLERANCE_MS = 60_000L

    /** Stops walking huge trees; a project with more files than this is not a typical archive. */
    const val MAX_ENTRIES = 50_000

    /** What [clamp] did: the files and folders it re-dated, and those it could not change. */
    data class Result(val fixed: List<File>, val failed: List<File>) {
        val isEmpty: Boolean get() = fixed.isEmpty() && failed.isEmpty()
    }

    /**
     * Sets every file and folder under [root] dated after [now] + [TOLERANCE_MS] to [now].
     * Skips build output ([skipped], plus what [SourceArchive] leaves out of a project's
     * source) and symbolic links, which may point outside the project.
     */
    fun clamp(root: File, now: Long, skipped: Set<File> = emptySet()): Result {
        val fixed = mutableListOf<File>()
        val failed = mutableListOf<File>()
        val skippedPaths = skipped.map { it.absoluteFile.normalize() }.toSet()
        var visited = 0

        fun check(file: File) {
            if (file.lastModified() <= now + TOLERANCE_MS) return
            if (file.setLastModified(now)) fixed += file else failed += file
        }

        fun visit(dir: File, atRoot: Boolean) {
            for (child in dir.listFiles().orEmpty()) {
                if (++visited > MAX_ENTRIES) return
                if (SourceFiles.isSymlink(child)) continue
                if (child.isDirectory) {
                    val skip = child.name in SourceArchive.SKIPPED_DIRS ||
                        (atRoot && child.name in SourceArchive.SKIPPED_ROOT_DIRS) ||
                        child.absoluteFile.normalize() in skippedPaths
                    if (skip) continue
                    visit(child, atRoot = false)
                }
                check(child)
            }
        }

        if (!root.isDirectory) return Result(emptyList(), emptyList())
        visit(root, atRoot = true)
        check(root)
        return Result(fixed, failed)
    }

    /** Lines for the build log explaining [result], relative to [root]. Empty when nothing changed. */
    fun report(result: Result, root: File): List<String> {
        if (result.isEmpty) return emptyList()
        fun names(files: List<File>) = files.take(5).joinToString { it.relativeToOrSelf(root).path.ifEmpty { "." } } +
            if (files.size > 5) " and ${files.size - 5} more" else ""
        val lines = mutableListOf<String>()
        if (result.fixed.isNotEmpty()) {
            lines += "Set the date of ${result.fixed.size} file(s) dated in the future to now (" + names(result.fixed) +
                "). This happens with archives made in another time zone; without it the build would never be up to date."
        }
        if (result.failed.isNotEmpty()) {
            lines += "Could not change the date of ${result.failed.size} file(s) dated in the future (" + names(result.failed) +
                "). If the build loops, copy the project again or check the phone's date and time."
        }
        return lines
    }
}
