package io.nativeforge.feature.runner.bridge

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context

/** `nf/clipboard.h`: text on the clipboard. */
object ClipboardBridge {

    private fun manager(): ClipboardManager? =
        HostBridge.activity()?.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager

    @JvmStatic
    fun set(text: ByteArray?): Int {
        val manager = manager() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            manager.setPrimaryClip(ClipData.newPlainText("text", text.textOrEmpty()))
            HostBridge.RESULT_OK
        }
    }

    /** The text on the clipboard, or null when it holds none or the program is not in front (Android 10+). */
    @JvmStatic
    fun get(): ByteArray? {
        val clip = runCatching { manager()?.primaryClip }.getOrNull() ?: return null
        if (clip.itemCount == 0) return null
        return clip.getItemAt(0).text?.toString()?.toByteArray()
    }
}
