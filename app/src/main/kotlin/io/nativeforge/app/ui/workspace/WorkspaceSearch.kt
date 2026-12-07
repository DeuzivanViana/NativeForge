package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.core.project.search.ProjectSearch
import io.nativeforge.core.project.search.SearchMatch
import io.nativeforge.core.project.search.SearchQuery
import io.nativeforge.core.project.search.SearchResult
import io.nativeforge.feature.editor.EditorDocument
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/** "Search in project": the last query, its results and the replacement text. */
data class ProjectSearchState(
    val query: SearchQuery = SearchQuery(""),
    val replacement: String = "",
    val running: Boolean = false,
    val result: SearchResult = SearchResult.EMPTY,
    /** Invalid regular expression, or null. */
    val error: String? = null,
)

/** Search and replace across the project's text files, unsaved editor text included. */
internal class WorkspaceSearch(private val host: WorkspaceHost) {
    private val _state = MutableStateFlow(ProjectSearchState())
    val state: StateFlow<ProjectSearchState> = _state.asStateFlow()
    private var job: Job? = null

    /** Searches every text file of the project (unsaved editor text included), after a short pause for typing. */
    fun search(query: SearchQuery) {
        job?.cancel()
        _state.update { it.copy(query = query, error = null) }
        val root = host.project?.root ?: return
        if (query.text.isEmpty()) {
            _state.update { it.copy(running = false, result = SearchResult.EMPTY) }
            return
        }
        ProjectSearch.compile(query).exceptionOrNull()?.let { error ->
            val reason = error.message?.lineSequence()?.firstOrNull().orEmpty()
            _state.update { it.copy(running = false, result = SearchResult.EMPTY, error = host.strings.get(R.string.search_invalid_regex, reason)) }
            return
        }
        job = host.scope.launch {
            delay(DEBOUNCE_MS)
            _state.update { it.copy(running = true) }
            val unsaved = unsavedTexts()
            val result = withContext(host.io) {
                val context = coroutineContext
                ProjectSearch.search(root, query, textOf = { unsaved[it.path] }, checkCancelled = { context.ensureActive() })
            }
            _state.update { it.copy(running = false, result = result) }
        }
    }

    fun setReplacement(text: String) = _state.update { it.copy(replacement = text) }

    /** Opens a search result in the focused editor and selects the match. */
    fun openMatch(file: File, match: SearchMatch) {
        val controller = host.focusedEditor
        val length = match.end - match.start
        if (controller.document?.path == file.path) {
            controller.select(match.line, match.column, length)
            controller.focus()
            return
        }
        host.openFile(file, inSplit = controller === host.splitEditor)
        host.scope.launch {
            delay(OPEN_SETTLE_MS)
            host.focusedEditor.select(match.line, match.column, length)
            host.focusedEditor.focus()
        }
    }

    /**
     * Replaces every match of the current search in the files of the result. Files shown in
     * an editor are edited there (one undo step, left unsaved); other files with unsaved
     * changes are edited in memory; the rest are rewritten on disk.
     */
    fun replaceAll() {
        val search = _state.value
        val files = search.result.files.map { it.file }
        if (files.isEmpty() || search.running) return
        job?.cancel()
        host.scope.launch {
            var total = 0
            var changed = 0
            var failed = 0
            for (file in files) {
                val count = replaceIn(file, search) ?: run { failed++; 0 }
                if (count > 0) { total += count; changed++ }
            }
            val strings = host.strings
            val summary = strings.get(
                R.string.search_replaced_summary,
                strings.plural(R.plurals.search_occurrence_count, total, total),
                strings.plural(R.plurals.common_file_count, changed, changed),
            )
            host.showMessage(if (failed > 0) strings.get(R.string.search_replaced_with_failures, summary, failed) else summary)
            if (host.state.value.git != null) host.refreshGit()
            search(search.query)
        }
    }

    /** Replaces the matches in one file; the number replaced, or null when the file could not be rewritten. */
    private suspend fun replaceIn(file: File, search: ProjectSearchState): Int? {
        val path = file.path
        val controller = host.editorShowing(path)
        val document = host.documents[path]
        return when {
            controller != null && document != null -> {
                val replacements = ProjectSearch.replacements(document.text(), search.query, search.replacement)
                if (replacements.isNotEmpty()) controller.applyReplacements(replacements)
                replacements.size
            }
            document != null && path in host.state.value.dirtyFiles -> {
                val (text, count) = ProjectSearch.replace(document.text(), search.query, search.replacement)
                if (count > 0) {
                    host.documents[path] = EditorDocument(path, text)
                    host.intel.textChanged(path, text)
                }
                count
            }
            else -> {
                val written = withContext(host.io) {
                    runCatching {
                        val (text, count) = ProjectSearch.replace(file.readText(), search.query, search.replacement)
                        if (count > 0) file.writeText(text)
                        text to count
                    }
                }.getOrNull() ?: return null
                val (text, count) = written
                if (count > 0 && host.documents.remove(path) != null) host.intel.textChanged(path, text)
                count
            }
        }
    }

    private fun unsavedTexts(): Map<String, String> {
        val dirty = host.state.value.dirtyFiles
        return host.documents.filterKeys { it in dirty }.mapValues { it.value.text() }
    }

    private companion object {
        const val DEBOUNCE_MS = 250L

        /** Time for a newly opened file to reach the editor before the match is selected. */
        const val OPEN_SETTLE_MS = 150L
    }
}
