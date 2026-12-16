package io.nativeforge.core.build

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.project.model.Project

/**
 * "Clean build": deletes what earlier builds left in the project's build folder, so the next
 * build compiles everything and CMake (or another generator) configures from scratch. Useful
 * after changing compilers, flags or libraries by hand, or when a build folder got into a bad
 * state.
 *
 * Kept: `.nativeforge`, where code intelligence keeps its compile database and index (rebuilding
 * the index takes minutes and does not depend on the build outputs). Make and Ninja projects
 * that write their outputs next to their sources keep those: only their own `clean` target knows
 * which files they are.
 */
object BuildCleaner {

    /** Entries of the build folder that a clean keeps. */
    val KEPT = setOf(".nativeforge")

    /** [removed] entries of the build folder went away; [failed] lists paths that could not be deleted. */
    data class Result(val removed: Int, val failed: List<String>)

    /** Cleans [project]'s build folder. Blocking I/O. */
    fun clean(project: Project): Result {
        val build = project.buildDirectory
        // A link could lead anywhere (another project, shared storage): never delete through it.
        if (SafeFiles.isSymlink(build)) return Result(0, listOf(build.path))
        var removed = 0
        val failed = mutableListOf<String>()
        build.listFiles().orEmpty().sortedBy { it.name }.forEach { entry ->
            if (entry.name in KEPT) return@forEach
            if (SafeFiles.deleteTree(entry)) removed++ else failed += entry.path
        }
        return Result(removed, failed)
    }
}
