package io.nativeforge.core.common.coroutines

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers

/** Injectable dispatchers so tests can substitute a test dispatcher. */
interface DispatcherProvider {
    /** Blocking file and network I/O that the user is waiting for. */
    val io: CoroutineDispatcher

    /** CPU work that the user is waiting for. */
    val default: CoroutineDispatcher

    /**
     * Heavy work that nobody waits for: project summaries, git status, starting clangd. On a
     * phone it runs below the UI's priority, so it never takes a frame from the screen; child
     * processes started from it (clangd) inherit that priority. Same as [io] by default.
     */
    val background: CoroutineDispatcher get() = io
}

object DefaultDispatcherProvider : DispatcherProvider {
    override val io: CoroutineDispatcher = Dispatchers.IO
    override val default: CoroutineDispatcher = Dispatchers.Default
}
