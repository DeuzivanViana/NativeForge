package io.nativeforge.core.common.coroutines

import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/** How long an action may take before the user is told that it runs. */
const val SLOW_NOTICE_MILLIS = 200L

/**
 * Runs [block] and, when it takes longer than [afterMillis], calls [show]; [hide] follows once it
 * ends, also when it failed or was cancelled. For actions that are usually instant: those would
 * only make the notice flash. Actions known to take long should show their notice at once.
 *
 * [show] and [hide] run in the caller's context (the main thread, in view models).
 */
suspend fun <T> withSlowNotice(
    show: () -> Unit,
    hide: () -> Unit,
    afterMillis: Long = SLOW_NOTICE_MILLIS,
    block: suspend () -> T,
): T {
    var shown = false
    try {
        return coroutineScope {
            val notice = launch {
                delay(afterMillis)
                shown = true
                show()
            }
            try {
                block()
            } finally {
                notice.cancel()
            }
        }
    } finally {
        if (shown) hide()
    }
}
