package io.nativeforge.feature.runner.bridge

import android.app.Activity
import android.content.Intent
import android.content.pm.PackageInfo
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.drawable.Drawable
import android.os.Build
import android.util.Log
import io.nativeforge.feature.runner.FileOpener
import java.io.File
import java.io.IOException

/** `nf/package.h`: what is in an APK file, and installing it. */
object PackageBridge {

    private const val TAG = "NativeForgeBridge"
    private const val APK = "application/vnd.android.package-archive"
    private const val LARGEST_ICON = 1024

    /** Label, package name, version name, version code, minimum and target SDK, each followed by a zero byte; null when unreadable. */
    @JvmStatic
    fun read(path: ByteArray?): ByteArray? {
        val activity = HostBridge.activity() ?: return null
        val info = parse(activity, path.textOrEmpty()) ?: return null
        val app = info.applicationInfo ?: return null
        @Suppress("DEPRECATION")
        val versionCode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) info.longVersionCode else info.versionCode.toLong()
        val fields = listOf(
            app.loadLabel(activity.packageManager), info.packageName, info.versionName.orEmpty(), versionCode, app.minSdkVersion, app.targetSdkVersion,
        )
        return fields.joinToString("") { "$it\u0000" }.toByteArray()
    }

    /** Draws the app's icon as a square of [size] pixels in a PNG file. */
    @JvmStatic
    fun saveIcon(path: ByteArray?, png: ByteArray?, size: Int): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        if (size !in 1..LARGEST_ICON) return HostBridge.RESULT_FAILED
        val app = parse(activity, path.textOrEmpty())?.applicationInfo ?: return HostBridge.RESULT_FAILED
        return HostBridge.attempt {
            val bitmap = draw(app.loadIcon(activity.packageManager), size)
            try {
                File(png.textOrEmpty()).outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
                HostBridge.RESULT_OK
            } catch (e: IOException) {
                Log.w(TAG, "Could not save the icon", e)
                HostBridge.RESULT_FAILED
            } finally {
                bitmap.recycle()
            }
        }
    }

    /** Opens the system's installer, which asks the user. */
    @JvmStatic
    fun install(path: ByteArray?): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        val uri = FileOpener.uriFor(activity, path.textOrEmpty()) ?: return HostBridge.RESULT_FAILED
        return HostBridge.attempt {
            // Throws when the app does not declare the permission: the installer would close without a word.
            activity.packageManager.canRequestPackageInstalls()
            activity.startActivity(Intent(Intent.ACTION_VIEW).setDataAndType(uri, APK).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION))
            HostBridge.RESULT_OK
        }
    }

    private fun parse(activity: Activity, path: String): PackageInfo? {
        val info = try {
            activity.packageManager.getPackageArchiveInfo(path, 0)
        } catch (e: RuntimeException) { // some versions throw on damaged files
            Log.w(TAG, "Could not read $path", e)
            null
        }
        // Without these the label and the icon would be looked up in the installed app.
        info?.applicationInfo?.run {
            sourceDir = path
            publicSourceDir = path
        }
        return info
    }

    private fun draw(icon: Drawable, size: Int): Bitmap {
        val bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888)
        icon.setBounds(0, 0, size, size)
        icon.draw(Canvas(bitmap))
        return bitmap
    }
}
