package io.nativeforge.feature.runner

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.Intent
import android.net.Uri
import android.util.Log
import android.webkit.MimeTypeMap
import androidx.core.content.FileProvider
import java.io.File

/**
 * Hands a file to other apps ("Open with", "Share") for native programs, called through JNI.
 *
 * Since Android 7 an app may not pass a `file://` path to another app: it has to send a
 * `content://` URI from a content provider and grant read access to it. Native code cannot
 * declare a provider, so the hosts do: [ProgramFileProvider] serves any file the program
 * itself can read, and only to the app the user picks, for as long as that app needs it.
 *
 * It works in every host (NativeActivity, SDL3, SDL2) and in exported apps. Native code finds
 * this class through the activity's class loader, like [NfcReader]; the methods are static
 * for JNI, and their names and signatures are part of what programs rely on: keep them.
 */
object FileOpener {

    /** The chooser was shown. */
    const val OK = 0

    /** No installed app handles this kind of file. */
    const val NO_APP = 1

    /** The file does not exist or cannot be shared (see the log). */
    const val FAILED = 2

    private const val TAG = "NativeForgeFiles"

    /** The authority of [ProgramFileProvider]; exported apps get it renamed with their package. */
    private fun authority(activity: Activity) = activity.packageName + ".programfiles"

    /** The MIME type Android associates with the file's extension, or `application/octet-stream`. */
    @JvmStatic
    fun mimeTypeOf(path: String): String {
        val extension = path.substringAfterLast('/').substringAfterLast('.', "").lowercase()
        return MimeTypeMap.getSingleton().getMimeTypeFromExtension(extension) ?: "application/octet-stream"
    }

    /**
     * Shows the apps that can view [path] (ACTION_VIEW) and lets the user pick one. [mimeType]
     * may be null or empty to use [mimeTypeOf]; [chooserTitle] may be null for the system's own.
     */
    @JvmStatic
    fun open(activity: Activity, path: String, mimeType: String?, chooserTitle: String?): Int {
        val uri = uriFor(activity, path) ?: return FAILED
        val intent = Intent(Intent.ACTION_VIEW)
            .setDataAndType(uri, mimeType?.takeIf { it.isNotEmpty() } ?: mimeTypeOf(path))
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        return start(activity, Intent.createChooser(intent, chooserTitle))
    }

    /** Sends [path] to another app (ACTION_SEND), for example a messenger or a cloud drive. */
    @JvmStatic
    fun share(activity: Activity, path: String, mimeType: String?, chooserTitle: String?): Int {
        val uri = uriFor(activity, path) ?: return FAILED
        val intent = Intent(Intent.ACTION_SEND)
            .setType(mimeType?.takeIf { it.isNotEmpty() } ?: mimeTypeOf(path))
            .putExtra(Intent.EXTRA_STREAM, uri)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        // The grant travels with the clip data; EXTRA_STREAM alone is not enough on every version.
        intent.clipData = ClipData.newRawUri(File(path).name, uri)
        return start(activity, Intent.createChooser(intent, chooserTitle))
    }

    internal fun uriFor(activity: Activity, path: String): Uri? {
        val file = File(path)
        if (!file.isFile) {
            Log.w(TAG, "Not a readable file: $path")
            return null
        }
        return try {
            FileProvider.getUriForFile(activity, authority(activity), file)
        } catch (e: IllegalArgumentException) {
            Log.w(TAG, "Cannot share $path", e)
            null
        }
    }

    private fun start(activity: Activity, chooser: Intent): Int = try {
        activity.startActivity(chooser)
        OK
    } catch (_: ActivityNotFoundException) {
        NO_APP
    } catch (e: RuntimeException) {
        Log.w(TAG, "Could not start the chooser", e)
        FAILED
    }
}

/**
 * The content provider behind [FileOpener]. A subclass, so it does not clash with a
 * `FileProvider` the IDE declares itself. Not exported: other apps only reach the files
 * they were granted, one URI at a time.
 */
class ProgramFileProvider : FileProvider()
