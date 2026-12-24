package io.nativeforge.core.remote

import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.search.ProjectSearch
import io.nativeforge.core.project.search.SearchQuery
import kotlinx.serialization.json.JsonObject
import java.util.concurrent.CancellationException
import java.util.concurrent.locks.ReentrantLock

/**
 * "Search in project" for the browser: the app's own search ([ProjectSearch]) with limits. One
 * search runs at a time and each has a deadline, because a regular expression such as
 * `(a+)+$` can take for ever on one line and would keep a core of the phone busy.
 */
internal class SearchApi(
    private val deadlineMillis: Long = 10_000,
    private val clock: () -> Long = { System.nanoTime() / 1_000_000 },
) {
    private val running = ReentrantLock()

    /** The matches as JSON. `unsaved` maps paths to the text of files edited but not saved in the browser. */
    fun search(project: Project, body: JsonObject): JsonObject = exclusively {
        val query = query(body)
        val files = ProjectFiles(project.root)
        val unsaved = (body["unsaved"] as? JsonObject).orEmpty().mapNotNull { (path, text) ->
            text.stringOrNull()?.let { files.resolve(path).canonicalPath to it }
        }.toMap()
        val result = ProjectSearch.search(
            files.root,
            query,
            textOf = { unsaved[it.path] },
            maxMatches = MAX_MATCHES,
            checkCancelled = deadline(),
        )
        Json.obj(
            "total" to result.totalMatches,
            "truncated" to result.truncated,
            "files" to result.files.map { file ->
                mapOf(
                    "path" to file.relativePath,
                    "matches" to file.matches.map { mapOf("line" to it.line, "col" to it.column, "len" to it.end - it.start, "text" to it.preview, "from" to it.previewStart, "to" to it.previewEnd) },
                )
            },
        )
    }

    /** Replaces every match in `paths` on disk (the browser saves its files first); returns the changed paths. */
    fun replace(project: Project, files: ProjectFiles, body: JsonObject, onChanged: (String) -> Unit): JsonObject = exclusively {
        val query = query(body)
        val replacement = body.string("replacement").orEmpty()
        val check = deadline()
        var total = 0
        val changed = ArrayList<String>()
        for (path in body.strings("paths").distinct()) {
            val text = files.readText(path).text ?: continue
            val (updated, count) = ProjectSearch.replace(text, query, replacement, check)
            if (count == 0) continue
            files.write(path, updated.toByteArray())
            total += count
            changed += path
            onChanged(path)
        }
        Json.obj("total" to total, "changed" to changed)
    }

    private fun query(body: JsonObject): SearchQuery {
        val query = SearchQuery(
            text = body.string("text").orEmpty(),
            matchCase = body.bool("matchCase") == true,
            wholeWord = body.bool("wholeWord") == true,
            regex = body.bool("regex") == true,
        )
        require(query.text.length <= MAX_QUERY) { "The search text is too long" }
        ProjectSearch.compile(query).exceptionOrNull()?.let {
            throw IllegalArgumentException("Invalid regular expression: ${it.message?.lineSequence()?.firstOrNull().orEmpty()}")
        }
        return query
    }

    private fun deadline(): () -> Unit {
        val end = clock() + deadlineMillis
        return { if (clock() > end) throw SearchTimeout() }
    }

    private fun exclusively(block: () -> JsonObject): JsonObject {
        // A search already running holds this for its deadline at most.
        check(running.tryLock(deadlineMillis + 2_000, java.util.concurrent.TimeUnit.MILLISECONDS)) { "Another search is running" }
        try {
            return block()
        } catch (e: SearchTimeout) {
            throw FileAccessException(408, "The search took too long. Try a simpler expression.")
        } finally {
            running.unlock()
        }
    }

    private class SearchTimeout : CancellationException("Search deadline")

    private companion object {
        const val MAX_MATCHES = 2_000
        const val MAX_QUERY = 1_000
    }
}
