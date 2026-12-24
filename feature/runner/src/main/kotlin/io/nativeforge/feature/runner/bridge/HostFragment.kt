@file:Suppress("DEPRECATION") // The platform fragment: NativeActivity and SDLActivity are not AndroidX activities.

package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.app.Fragment
import android.content.Intent
import android.util.SparseArray

/**
 * An invisible fragment that receives activity results and permission answers for the bridge, so
 * it works in any host without touching what the host itself does with them (SDL has its own
 * file dialogs and permission requests).
 *
 * Android recreates it with the activity after the process died; the requests are gone then and
 * their results are ignored.
 */
class HostFragment : Fragment() {

    private val results = SparseArray<(Int, Intent?) -> Unit>()
    private val permissions = SparseArray<() -> Unit>()
    private var nextCode = 1

    private fun code(): Int = nextCode.also { nextCode = if (it >= 0xFFFF) 1 else it + 1 }

    /** Main thread only. [done] gets the result code and data once the other screen closes. */
    internal fun start(intent: Intent, done: (Int, Intent?) -> Unit) {
        val code = code()
        results.put(code, done)
        try {
            startActivityForResult(intent, code)
        } catch (e: RuntimeException) {
            results.remove(code)
            throw e
        }
    }

    /** Main thread only. [done] runs when the user answered; check the permissions then. */
    internal fun askPermissions(names: Array<String>, done: () -> Unit) {
        val code = code()
        permissions.put(code, done)
        requestPermissions(names, code)
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        val done = results.get(requestCode) ?: return
        results.remove(requestCode)
        done(resultCode, data)
    }

    @Deprecated("Deprecated in Java")
    override fun onRequestPermissionsResult(requestCode: Int, names: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, names, grantResults)
        val done = permissions.get(requestCode) ?: return
        permissions.remove(requestCode)
        done()
    }

    internal companion object {
        private const val TAG = "nativeforge-bridge"

        /** The fragment of [activity], added on first use. Main thread only. */
        fun of(activity: Activity): HostFragment {
            val manager = activity.fragmentManager
            (manager.findFragmentByTag(TAG) as? HostFragment)?.let { return it }
            val fragment = HostFragment()
            manager.beginTransaction().add(fragment, TAG).commitAllowingStateLoss()
            manager.executePendingTransactions()
            return fragment
        }
    }
}
