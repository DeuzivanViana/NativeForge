package io.nativeforge.feature.runner

import android.Manifest
import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.nfc.NfcAdapter
import android.nfc.Tag
import android.provider.Settings
import android.util.Log
import java.util.concurrent.ConcurrentLinkedQueue

/**
 * NFC tag reading for native programs, called through JNI.
 *
 * Android hands tags to a Java callback ([NfcAdapter.ReaderCallback]), and C or C++ code
 * cannot implement a Java interface by itself. This object is that callback, nothing more:
 * a program calls [start] with its activity, takes each tag held to the phone from [poll],
 * and reads it with the regular `android.nfc` classes (`Tag`, `Ndef`, `NfcA`...) itself.
 *
 * It works in every host (NativeActivity, SDL3, SDL2) and in exported apps. Those need the
 * `android.permission.NFC` permission, which the NFC example turns on in its export settings.
 *
 * Native code finds this class through the activity's class loader
 * (`activity.getClass().getClassLoader().loadClass("io.nativeforge.feature.runner.NfcReader")`),
 * because `FindClass` on a native thread only sees the system classes. The methods are static
 * for JNI, and their names and signatures are part of what programs rely on: keep them.
 */
object NfcReader {

    /** The phone has no NFC chip. */
    const val UNSUPPORTED = 0

    /** NFC is turned off in the system settings. */
    const val DISABLED = 1

    /** NFC is on: tags held to the phone reach [poll] once [start] was called. */
    const val ENABLED = 2

    /** The app does not declare `android.permission.NFC` (an exported app without it). */
    const val NO_PERMISSION = 3

    private const val TAG = "NativeForgeNfc"

    /** Tags not taken yet; the oldest is dropped beyond this many. */
    private const val QUEUE_LIMIT = 8

    private val tags = ConcurrentLinkedQueue<Tag>()

    private val callback = NfcAdapter.ReaderCallback { tag ->
        tags.add(tag)
        while (tags.size > QUEUE_LIMIT) tags.poll()
    }

    /** Every technology Android can poll for. NDEF is read during discovery, so `Ndef.getCachedNdefMessage()` works without connecting. */
    private const val READER_FLAGS = NfcAdapter.FLAG_READER_NFC_A or NfcAdapter.FLAG_READER_NFC_B or
        NfcAdapter.FLAG_READER_NFC_F or NfcAdapter.FLAG_READER_NFC_V or NfcAdapter.FLAG_READER_NFC_BARCODE

    /** [UNSUPPORTED], [DISABLED], [ENABLED] or [NO_PERMISSION]. Cheap: programs may ask every frame. */
    @JvmStatic
    fun status(context: Context): Int {
        val adapter = NfcAdapter.getDefaultAdapter(context) ?: return UNSUPPORTED
        if (context.checkSelfPermission(Manifest.permission.NFC) != PackageManager.PERMISSION_GRANTED) return NO_PERMISSION
        return if (adapter.isEnabled) ENABLED else DISABLED
    }

    /**
     * Starts reader mode for [activity] and returns [status]. While it is on, tags go to this
     * program instead of opening other apps. Android pauses it with the activity and turns it
     * back on when the activity resumes, also after NFC is switched on in the settings.
     */
    @JvmStatic
    fun start(activity: Activity): Int {
        val status = status(activity)
        if (status == UNSUPPORTED || status == NO_PERMISSION) return status
        val adapter = NfcAdapter.getDefaultAdapter(activity) ?: return UNSUPPORTED
        tags.clear()
        activity.runOnUiThread {
            try {
                adapter.enableReaderMode(activity, callback, READER_FLAGS, null)
            } catch (e: RuntimeException) {
                // IllegalStateException when the activity is no longer resumed, SecurityException without the permission.
                Log.w(TAG, "Could not start NFC reader mode", e)
            }
        }
        return status
    }

    /** Stops reader mode for [activity]; tags open other apps again. Also happens when the activity ends. */
    @JvmStatic
    fun stop(activity: Activity) {
        val adapter = NfcAdapter.getDefaultAdapter(activity) ?: return
        activity.runOnUiThread {
            try {
                adapter.disableReaderMode(activity)
            } catch (e: RuntimeException) {
                Log.w(TAG, "Could not stop NFC reader mode", e)
            }
        }
        tags.clear()
    }

    /** The oldest tag read since the last call, or null. A tag is only valid while it stays near the phone. */
    @JvmStatic
    fun poll(): Tag? = tags.poll()

    /** Opens the system screen where NFC is switched on. Returns false if no such screen exists. */
    @JvmStatic
    fun openSettings(activity: Activity): Boolean {
        for (action in listOf(Settings.ACTION_NFC_SETTINGS, Settings.ACTION_WIRELESS_SETTINGS)) {
            try {
                activity.startActivity(Intent(action))
                return true
            } catch (_: ActivityNotFoundException) {
                // Some phones have no NFC screen of their own: try the wireless one.
            }
        }
        return false
    }
}
