package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.os.Handler
import android.os.Looper
import android.util.Log
import java.lang.ref.WeakReference
import java.util.concurrent.ConcurrentLinkedQueue

/**
 * The Java side of the `android-bridge` library (`packages/android-bridge`), which gives C and C++
 * programs the Android APIs that have no NDK counterpart.
 *
 * `libnfandroid.so` finds the classes of this package in `JNI_OnLoad` and calls their static
 * methods. Class names, method names and signatures are therefore public API, as with
 * [io.nativeforge.feature.runner.NfcReader]: add new ones, never change these.
 *
 * Conventions: text crosses JNI as UTF-8 bytes (JNI's own strings cannot hold emoji), methods
 * return one of the `RESULT_` codes, and answers that take time are [post]ed as events, which the
 * program reads with `nf_poll_event`. No method makes the program's thread wait for the main one.
 */
object HostBridge {

    // Values of nf_result in nf/types.h.
    const val RESULT_OK = 0
    const val RESULT_CANCELLED = 1
    const val RESULT_FAILED = 2
    const val RESULT_UNAVAILABLE = 3
    const val RESULT_NO_PERMISSION = 4
    const val RESULT_DISABLED = 5

    // Values of nf_event_type in nf/types.h.
    internal const val EVENT_PERMISSION = 1
    internal const val EVENT_DIALOG = 2
    internal const val EVENT_FILE_PICKED = 3
    internal const val EVENT_FILE_SAVED = 4
    internal const val EVENT_SPOKEN = 5
    internal const val EVENT_HEARD = 6
    internal const val EVENT_NOTIFICATION = 7
    internal const val EVENT_BIOMETRIC = 8

    /** Numbers an event carries besides type, id and result. */
    private const val VALUES = 5
    private const val HEADER = 3

    /** Events not taken yet; the oldest is dropped beyond this many (a program that never polls). */
    private const val QUEUE_LIMIT = 256

    private const val TAG = "NativeForgeBridge"

    private class Event(val numbers: IntArray, val text: ByteArray)

    private val events = ConcurrentLinkedQueue<Event>()

    @Volatile private var host = WeakReference<Activity>(null)

    internal val main = Handler(Looper.getMainLooper())

    /** Called by every graphical host before its program starts. */
    internal fun attach(activity: Activity) {
        host = WeakReference(activity)
        NotifyBridge.onIntent(activity.intent)
    }

    /** The activity the program runs in, or null when it is gone. */
    @JvmStatic
    fun activity(): Activity? = host.get()?.takeUnless { it.isDestroyed }

    /**
     * Takes the oldest event: writes type, id, result and up to five values to [numbers] and
     * returns its text as UTF-8 (often empty), or returns null when there is none.
     */
    @JvmStatic
    fun nextEvent(numbers: IntArray): ByteArray? {
        val event = events.poll() ?: return null
        event.numbers.copyInto(numbers, endIndex = minOf(event.numbers.size, numbers.size))
        return event.text
    }

    internal fun post(type: Int, id: Int, result: Int, text: String = "", vararg values: Int) {
        val numbers = IntArray(HEADER + VALUES)
        numbers[0] = type
        numbers[1] = id
        numbers[2] = result
        values.copyInto(numbers, HEADER, endIndex = minOf(values.size, VALUES))
        events.add(Event(numbers, text.toByteArray()))
        while (events.size > QUEUE_LIMIT) events.poll()
    }

    /**
     * Runs [action] on the main thread with the program's activity. If it throws, [failed] runs
     * instead of taking the program down (a dialog on a closing activity, a missing app...).
     */
    internal fun onMain(failed: () -> Unit = {}, action: (Activity) -> Unit): Int {
        val activity = activity() ?: return RESULT_UNAVAILABLE
        activity.runOnUiThread {
            try {
                action(activity)
            } catch (e: RuntimeException) {
                Log.w(TAG, "Android refused the request", e)
                failed()
            }
        }
        return RESULT_OK
    }

    /** Runs [action] here and turns what Android throws into a result code. */
    internal inline fun attempt(action: () -> Int): Int = try {
        action()
    } catch (e: SecurityException) {
        Log.w(TAG, "A permission is missing", e)
        RESULT_NO_PERMISSION
    } catch (e: android.content.ActivityNotFoundException) {
        RESULT_UNAVAILABLE
    } catch (e: RuntimeException) {
        Log.w(TAG, "Android refused the request", e)
        RESULT_FAILED
    }
}

/** UTF-8 bytes from native code as text; null stays null. */
internal fun ByteArray?.text(): String? = this?.toString(Charsets.UTF_8)

/** The same, with "" for null. */
internal fun ByteArray?.textOrEmpty(): String = text().orEmpty()
