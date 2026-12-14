package io.nativeforge.core.project.widget

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.project.ProjectJson
import kotlinx.serialization.Serializable
import java.io.File

/**
 * Which project each home screen widget runs: an app widget id mapped to a project key
 * ([io.nativeforge.core.project.model.Project.key]). Lives in the app's private storage, so
 * other apps can neither read nor change it, and holds nothing secret: only ids and keys.
 *
 * A key is only a name to look up again through
 * [io.nativeforge.core.project.ProjectRepository.open], which accepts workspace projects and
 * folders the user opened; see [ProjectWidgets].
 */
class WidgetBindings(private val file: File) {
    private val lock = Any()

    fun bind(widgetId: Int, projectKey: String) {
        require(widgetId > 0) { "Invalid widget id $widgetId" }
        require(isValidKey(projectKey)) { "Invalid project key" }
        synchronized(lock) { write(read() + (widgetId to projectKey)) }
    }

    fun projectFor(widgetId: Int): String? = synchronized(lock) { read()[widgetId] }

    /** Widget ids that run the project with [projectKey]. */
    fun widgetsOf(projectKey: String): Set<Int> = synchronized(lock) {
        read().filterValues { it == projectKey }.keys
    }

    fun all(): Map<Int, String> = synchronized(lock) { read() }

    /** Forgets widgets the user removed from the home screen. */
    fun remove(widgetIds: Collection<Int>) = synchronized(lock) {
        val bindings = read()
        if (widgetIds.any { it in bindings }) write(bindings - widgetIds.toSet())
    }

    /** Keeps only [widgetIds], the widgets the home screen still has (drops ids left by a crash or a reinstall). */
    fun retainOnly(widgetIds: Set<Int>) = synchronized(lock) {
        val bindings = read()
        if (!widgetIds.containsAll(bindings.keys)) write(bindings.filterKeys { it in widgetIds })
    }

    private fun read(): Map<Int, String> = runCatching {
        if (!file.isFile) return emptyMap()
        ProjectJson.decodeFromString(StoredBindings.serializer(), file.readText()).widgets
            .filter { it.id > 0 && isValidKey(it.project) }
            .associate { it.id to it.project }
    }.getOrDefault(emptyMap())

    private fun write(bindings: Map<Int, String>) {
        val stored = StoredBindings(bindings.entries.sortedBy { it.key }.map { StoredBinding(it.key, it.value) })
        SafeFiles.writeTextAtomically(file, ProjectJson.encodeToString(StoredBindings.serializer(), stored))
    }

    companion object {
        private const val MAX_KEY_LENGTH = 4096

        internal fun isValidKey(key: String): Boolean =
            key.isNotBlank() && key.length <= MAX_KEY_LENGTH && key.none { it == '\u0000' || it == '\n' || it == '\r' }
    }
}

@Serializable
internal data class StoredBinding(val id: Int, val project: String)

@Serializable
internal data class StoredBindings(val widgets: List<StoredBinding> = emptyList())
