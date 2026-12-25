package io.nativeforge.core.codeintel

import io.nativeforge.core.common.text.SourceText
import io.nativeforge.core.lsp.Location
import io.nativeforge.core.project.search.FileMatches
import io.nativeforge.core.project.search.ProjectSearch
import io.nativeforge.core.project.search.SearchResult
import io.nativeforge.core.project.tree.ProjectFiles
import java.io.File

/** "Find references": clangd's locations as a list like Search in project's. */
data class ReferenceList(
    val files: List<FileMatches>,
    val totalMatches: Int,
    /** References in files outside the project (system or library headers), not listed. */
    val outside: Int,
) {
    val asSearchResult: SearchResult get() = SearchResult(files, totalMatches, truncated = false)
}

object ReferenceResults {

    /**
     * Groups [locations] by project file (in path order, each sorted by position) with a preview
     * of each line. [textOf] gives the editor's text of open files (unsaved changes included);
     * other files are read from disk.
     */
    fun build(locations: List<Location>, root: File, textOf: (File) -> String? = { null }): ReferenceList {
        var outside = 0
        val byFile = LinkedHashMap<File, MutableSet<Location>>()
        for (location in locations) {
            val file = location.file?.absoluteFile ?: continue
            if (!ProjectFiles.contains(root, file)) {
                outside++
                continue
            }
            byFile.getOrPut(file) { LinkedHashSet() } += location
        }
        val files = byFile.entries
            .map { (file, refs) -> file to refs }
            .sortedBy { (file, _) -> file.relativeTo(root.absoluteFile).path.lowercase() }
            .mapNotNull { (file, refs) ->
                val text = textOf(file) ?: runCatching { SourceText.read(file) }.getOrNull() ?: return@mapNotNull null
                val matches = refs
                    .sortedWith(compareBy({ it.range.start.line }, { it.range.start.character }))
                    .mapNotNull { ref ->
                        val start = ref.range.start
                        val length = if (ref.range.end.line == start.line) ref.range.end.character - start.character else Int.MAX_VALUE
                        ProjectSearch.matchAt(text, start.line, start.character, length)
                    }
                if (matches.isEmpty()) null else FileMatches(file, file.relativeTo(root.absoluteFile).path, matches)
            }
        return ReferenceList(files, files.sumOf { it.matches.size }, outside)
    }
}
