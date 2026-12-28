package io.nativeforge.feature.runner.bridge

import android.Manifest
import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Intent
import android.media.MediaScannerConnection
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.os.storage.StorageManager
import android.os.storage.StorageVolume
import android.provider.Settings
import android.util.Log
import java.io.File

/**
 * `nf/storage.h`: the whole shared storage, for programs that work with any file. Which permission that takes depends
 * on the phone and on the app's target SDK: a switch in the settings ("All files access") for apps that target
 * Android 11 or newer on such a phone, the classic storage permissions otherwise.
 */
object StorageBridge {

    private const val TAG = "NativeForgeBridge"
    private const val READ = Manifest.permission.READ_EXTERNAL_STORAGE
    private const val WRITE = Manifest.permission.WRITE_EXTERNAL_STORAGE

    private fun usesAllFilesAccess(activity: Activity): Boolean =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && activity.applicationInfo.targetSdkVersion >= Build.VERSION_CODES.R

    /** OK when the program may read the shared storage, NO_PERMISSION when it can ask, UNAVAILABLE when it is not declared. */
    @JvmStatic
    fun access(): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        if (!usesAllFilesAccess(activity)) return AppBridge.permissionStatus(READ.toByteArray())
        if (Environment.isExternalStorageManager()) return HostBridge.RESULT_OK
        val declared = AppBridge.permissionStatus(Manifest.permission.MANAGE_EXTERNAL_STORAGE.toByteArray())
        return if (declared == HostBridge.RESULT_UNAVAILABLE) declared else HostBridge.RESULT_NO_PERMISSION
    }

    /** Asks for it and posts an [HostBridge.EVENT_PERMISSION] once the user is back. */
    @JvmStatic
    fun requestAccess(id: Int): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        if (access() == HostBridge.RESULT_UNAVAILABLE) return HostBridge.RESULT_UNAVAILABLE
        if (!usesAllFilesAccess(activity)) return AppBridge.requestPermissions(id, "$READ,$WRITE".toByteArray())
        val answer = { HostBridge.post(HostBridge.EVENT_PERMISSION, id, access(), Manifest.permission.MANAGE_EXTERNAL_STORAGE) }
        return HostBridge.onMain(failed = answer) {
            // The settings screen gives no result: look at the switch when it closes.
            startFirst(it, settingsScreens(it)) { answer() }
        }
    }

    /** From the page of this app to what every phone has: some manufacturers left the first ones out. */
    private fun settingsScreens(activity: Activity): List<Intent> {
        val app = Uri.fromParts("package", activity.packageName, null)
        return listOf(
            Intent("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION", app),
            Intent("android.settings.MANAGE_ALL_FILES_ACCESS_PERMISSION"),
            Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, app),
        )
    }

    private fun startFirst(activity: Activity, intents: List<Intent>, done: () -> Unit) {
        for (intent in intents) {
            try {
                return HostFragment.of(activity).start(intent) { _, _ -> done() }
            } catch (e: ActivityNotFoundException) {
                Log.w(TAG, "No screen for ${intent.action}", e)
            } catch (e: SecurityException) {
                Log.w(TAG, "Not allowed to open ${intent.action}", e) // some manufacturers protect theirs
            }
        }
        done()
    }

    /**
     * The storage that is there now, the main one first. For each: its name, its path and its flags (`p`rimary,
     * `r`emovable, read-`o`nly), each followed by a zero byte.
     */
    @JvmStatic
    fun volumes(): ByteArray? {
        val activity = HostBridge.activity() ?: return null
        val manager = activity.getSystemService(StorageManager::class.java) ?: return null
        val text = StringBuilder()
        for (volume in manager.storageVolumes.sortedByDescending { it.isPrimary }) {
            val folder = folderOf(volume) ?: continue
            val readOnly = volume.state == Environment.MEDIA_MOUNTED_READ_ONLY
            if (!readOnly && volume.state != Environment.MEDIA_MOUNTED) continue
            text.append(volume.getDescription(activity)).append('\u0000').append(folder.path).append('\u0000')
            if (volume.isPrimary) text.append('p')
            if (volume.isRemovable) text.append('r')
            if (readOnly) text.append('o')
            text.append('\u0000')
        }
        return text.toString().toByteArray()
    }

    @Suppress("DEPRECATION") // The replacement has no path.
    private fun folderOf(volume: StorageVolume): File? = when {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.R -> volume.directory
        volume.isPrimary -> Environment.getExternalStorageDirectory()
        else -> volume.uuid?.let { File("/storage", it) }
    }

    /** Tells the gallery and other media apps that the file at [path] is new, changed or gone. */
    @JvmStatic
    fun scan(path: ByteArray?): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            MediaScannerConnection.scanFile(activity.applicationContext, arrayOf(path.textOrEmpty()), null, null)
            HostBridge.RESULT_OK
        }
    }
}
