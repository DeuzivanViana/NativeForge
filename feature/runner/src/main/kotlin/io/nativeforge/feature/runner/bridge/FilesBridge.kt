package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.provider.OpenableColumns
import android.util.Log
import io.nativeforge.core.common.ExternalFileName
import io.nativeforge.core.common.SafeFiles
import java.io.File
import java.io.IOException
import java.util.concurrent.atomic.AtomicInteger
import kotlin.concurrent.thread

/**
 * `nf/files.h`: the system's file picker. It reaches every folder and cloud drive the user can,
 * without a storage permission. Native code works with paths, not `content://` URIs, so a picked
 * file is copied into the cache and a saved one is copied out of the program's folder.
 */
object FilesBridge {

    private const val TAG = "NativeForgeBridge"
    private const val FOLDER = "picked"

    private val copies = AtomicInteger()

    /** Lets the user pick a file of [mimeType] (such as `image` + `/` + `*`); the event has the path of a copy. */
    @JvmStatic
    fun pick(id: Int, mimeType: ByteArray?): Int {
        val type = HostBridge.EVENT_FILE_PICKED
        return HostBridge.onMain(failed = { HostBridge.post(type, id, HostBridge.RESULT_UNAVAILABLE) }) { activity ->
            val intent = Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType(mimeType.text()?.takeIf(String::isNotEmpty) ?: "*/*")
            HostFragment.of(activity).start(intent) { result, data ->
                val uri = data?.data
                if (result != Activity.RESULT_OK || uri == null) {
                    HostBridge.post(type, id, HostBridge.RESULT_CANCELLED)
                } else {
                    copy(type, id) { copyIn(activity, uri).path }
                }
            }
        }
    }

    /** Lets the user choose where to put a copy of the file at [path], suggesting [name]. */
    @JvmStatic
    fun save(id: Int, path: ByteArray?, mimeType: ByteArray?, name: ByteArray?): Int {
        val source = File(path.textOrEmpty())
        if (!source.isFile) return HostBridge.RESULT_FAILED
        val type = HostBridge.EVENT_FILE_SAVED
        return HostBridge.onMain(failed = { HostBridge.post(type, id, HostBridge.RESULT_UNAVAILABLE) }) { activity ->
            val intent = Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType(mimeType.text()?.takeIf(String::isNotEmpty) ?: "application/octet-stream")
                .putExtra(Intent.EXTRA_TITLE, name.text()?.takeIf(String::isNotEmpty) ?: source.name)
            HostFragment.of(activity).start(intent) { result, data ->
                val uri = data?.data
                if (result != Activity.RESULT_OK || uri == null) {
                    HostBridge.post(type, id, HostBridge.RESULT_CANCELLED)
                } else {
                    copy(type, id) {
                        // "wt" also shortens a longer file that is being replaced.
                        val target = activity.contentResolver.openOutputStream(uri, "wt") ?: throw IOException("No stream for $uri")
                        target.use { out -> source.inputStream().use { it.copyTo(out) } }
                        source.path
                    }
                }
            }
        }
    }

    /** Files can be large or come from the network: copy on a thread, then post the path [work] returns. */
    private fun copy(type: Int, id: Int, work: () -> String) {
        thread(name = "nf-file-copy") {
            try {
                HostBridge.post(type, id, HostBridge.RESULT_OK, work())
            } catch (e: Exception) { // IOException, or whatever the other app's provider throws
                Log.w(TAG, "Could not copy the file", e)
                HostBridge.post(type, id, HostBridge.RESULT_FAILED)
            }
        }
    }

    private fun copyIn(activity: Activity, uri: Uri): File {
        val folder = File(activity.cacheDir, FOLDER)
        val number = copies.incrementAndGet()
        if (number == 1) SafeFiles.deleteTree(folder) // copies of earlier runs
        val target = File(File(folder, number.toString()).apply { mkdirs() }, ExternalFileName.clean(displayName(activity, uri)))
        try {
            val source = activity.contentResolver.openInputStream(uri) ?: throw IOException("No stream for $uri")
            source.use { input -> target.outputStream().use { input.copyTo(it) } }
        } catch (e: Exception) {
            target.delete()
            throw e
        }
        return target
    }

    private fun displayName(activity: Activity, uri: Uri): String? = runCatching {
        activity.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        }
    }.getOrNull()
}
