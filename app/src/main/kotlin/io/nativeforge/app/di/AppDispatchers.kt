package io.nativeforge.app.di

import io.nativeforge.core.common.coroutines.DispatcherProvider
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.asCoroutineDispatcher
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.ThreadFactory
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

/**
 * The app's dispatchers. [background] is a small pool of threads below the UI's priority for
 * heavy work nobody waits for (project summaries, git status, starting clangd).
 *
 * Android gives every thread of the app the same CPU weight, so a JGit status or a clangd
 * parse on a [Dispatchers.IO] thread competes with the UI thread for the same cores and costs
 * frames. At nice [BACKGROUND_NICE] such work still runs at full speed while the screen is
 * idle, but yields to the UI and render threads when they need the CPU. A process started
 * from one of these threads (clangd) inherits the nice value, and so do its own threads.
 */
object AppDispatchers : DispatcherProvider {
    override val io: CoroutineDispatcher = Dispatchers.IO
    override val default: CoroutineDispatcher = Dispatchers.Default
    override val background: CoroutineDispatcher by lazy { backgroundPool().asCoroutineDispatcher() }

    /**
     * Below the UI (0) but above Android's THREAD_PRIORITY_BACKGROUND (10): from 10 on, Android
     * also moves the thread to the background CPU group (the small cores on many phones), which
     * would make clangd's completions slow while typing.
     */
    private const val BACKGROUND_NICE = 5

    private fun backgroundPool(): ThreadPoolExecutor {
        val size = (Runtime.getRuntime().availableProcessors() / 2).coerceIn(2, 4)
        val ids = AtomicInteger()
        val factory = ThreadFactory { task ->
            Thread({
                runCatching { android.os.Process.setThreadPriority(BACKGROUND_NICE) }
                task.run()
            }, "nf-background-${ids.incrementAndGet()}").apply { isDaemon = true }
        }
        // Threads end after a minute without work, so an idle app holds none.
        return ThreadPoolExecutor(size, size, 60, TimeUnit.SECONDS, LinkedBlockingQueue(), factory)
            .apply { allowCoreThreadTimeOut(true) }
    }
}
