package io.nativeforge.feature.terminal

/**
 * Ordered terminal sessions with one of them selected, as the session tabs show them. Plain
 * logic, free of Android, so it is unit tested; [T] is the session itself. Not thread safe:
 * use it from the main thread only.
 */
class TerminalSessionList<T : Any> {

    /**
     * One session. [number] is the smallest one free when it was opened ("Shell 1", "Shell 2"),
     * so numbers are reused after a session closes; [customName] is null until it is renamed.
     */
    data class Entry<T : Any>(val id: Long, val number: Int, val session: T, val customName: String? = null) {
        fun displayName(defaultName: (Int) -> String): String = customName ?: defaultName(number)
    }

    private val entries = mutableListOf<Entry<T>>()
    private var nextId = 1L

    /** The selected session's id; null only when the list is empty. */
    var selectedId: Long? = null
        private set

    val all: List<Entry<T>> get() = entries.toList()
    val size: Int get() = entries.size
    val isEmpty: Boolean get() = entries.isEmpty()
    val selected: Entry<T>? get() = selectedId?.let(::get)

    operator fun get(id: Long): Entry<T>? = entries.firstOrNull { it.id == id }

    fun find(session: T): Entry<T>? = entries.firstOrNull { it.session === session }

    /** Adds [session] at the end and selects it. */
    fun add(session: T): Entry<T> {
        val used = entries.mapTo(HashSet()) { it.number }
        val number = generateSequence(1) { it + 1 }.first { it !in used }
        return Entry(nextId++, number, session).also {
            entries += it
            selectedId = it.id
        }
    }

    /** @return false when no session has this [id]. */
    fun select(id: Long): Boolean {
        if (get(id) == null) return false
        selectedId = id
        return true
    }

    /**
     * Renames a session; a blank [name] brings back the default one. Names are trimmed and cut
     * to [MAX_NAME_LENGTH] characters so a tab never fills the screen.
     * @return false when no session has this [id].
     */
    fun rename(id: Long, name: String?): Boolean {
        val index = entries.indexOfFirst { it.id == id }
        if (index < 0) return false
        val clean = name?.trim()?.take(MAX_NAME_LENGTH)?.ifEmpty { null }
        entries[index] = entries[index].copy(customName = clean)
        return true
    }

    /**
     * Removes a session. When it was the selected one, the selection moves to the session on its
     * right, or to the one on its left when it was the last.
     * @return the removed entry, or null when no session has this [id].
     */
    fun remove(id: Long): Entry<T>? {
        val index = entries.indexOfFirst { it.id == id }
        if (index < 0) return null
        val removed = entries.removeAt(index)
        if (selectedId == id) selectedId = entries.getOrNull(index)?.id ?: entries.lastOrNull()?.id
        return removed
    }

    /** Removes every session. @return the removed entries, in order. */
    fun clear(): List<Entry<T>> = all.also {
        entries.clear()
        selectedId = null
    }

    companion object {
        const val MAX_NAME_LENGTH = 32
    }
}
