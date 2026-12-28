package io.nativeforge.feature.runner.bridge

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.drawable.Drawable
import android.net.Uri
import android.os.Build
import android.provider.Settings
import android.util.Log
import io.nativeforge.feature.runner.FileOpener
import java.io.File
import java.io.IOException

/** `nf/package.h`: APK files and installed apps. */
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
        return zeroEnded(fieldsOf(info, app, activity.packageManager))
    }

    private fun fieldsOf(info: PackageInfo, app: ApplicationInfo, manager: PackageManager): List<Any> {
        @Suppress("DEPRECATION")
        val versionCode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) info.longVersionCode else info.versionCode.toLong()
        return listOf(app.loadLabel(manager), info.packageName, info.versionName.orEmpty(), versionCode, app.minSdkVersion, app.targetSdkVersion)
    }

    private fun zeroEnded(fields: List<Any>): ByteArray = fields.joinToString("") { "$it\u0000" }.toByteArray()

    /**
     * For every app this one may see: the fields of [read], then the path of its main APK, how many APKs it has, 1 if it
     * came with the phone, and when it was updated in seconds.
     */
    @JvmStatic
    fun installed(): ByteArray? {
        val manager = HostBridge.activity()?.packageManager ?: return null
        val apps = try {
            manager.getInstalledPackages(0)
        } catch (e: RuntimeException) { // the list may not fit in one message on phones with very many apps
            Log.w(TAG, "Could not list the apps", e)
            return null
        }
        return zeroEnded(
            apps.flatMap { info ->
                val app = info.applicationInfo ?: return@flatMap emptyList()
                val system = if (app.flags and ApplicationInfo.FLAG_SYSTEM != 0) 1 else 0
                fieldsOf(info, app, manager) + listOf(app.sourceDir.orEmpty(), partsOf(app).size, system, info.lastUpdateTime / 1000)
            },
        )
    }

    /** The paths of an installed app's APKs, the main one first. */
    @JvmStatic
    fun parts(id: ByteArray?): ByteArray? = installedApp(id)?.let { zeroEnded(partsOf(it)) }

    private fun partsOf(app: ApplicationInfo): List<String> = listOfNotNull(app.sourceDir) + app.splitSourceDirs.orEmpty()

    private fun installedApp(id: ByteArray?): ApplicationInfo? = try {
        HostBridge.activity()?.packageManager?.getApplicationInfo(id.textOrEmpty(), 0)
    } catch (_: PackageManager.NameNotFoundException) {
        null
    }

    /** Draws the app's icon as a square of [size] pixels in a PNG file. */
    @JvmStatic
    fun saveIcon(path: ByteArray?, png: ByteArray?, size: Int): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        if (size !in 1..LARGEST_ICON) return HostBridge.RESULT_FAILED
        val app = parse(activity, path.textOrEmpty())?.applicationInfo ?: return HostBridge.RESULT_FAILED
        return saveIcon(app, activity.packageManager, png, size)
    }

    /** The same for an app that is installed, named by its package. */
    @JvmStatic
    fun saveInstalledIcon(id: ByteArray?, png: ByteArray?, size: Int): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        if (size !in 1..LARGEST_ICON) return HostBridge.RESULT_FAILED
        return saveIcon(installedApp(id) ?: return HostBridge.RESULT_FAILED, activity.packageManager, png, size)
    }

    private fun saveIcon(app: ApplicationInfo, manager: PackageManager, png: ByteArray?, size: Int): Int =
        HostBridge.attempt {
            val bitmap = draw(app.loadIcon(manager), size)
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

    /** Starts an installed app. */
    @JvmStatic
    fun open(id: ByteArray?): Int = show { activity -> activity.packageManager.getLaunchIntentForPackage(id.textOrEmpty()) }

    /** The system's page of an installed app. */
    @JvmStatic
    fun details(id: ByteArray?): Int = show { Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, packageUri(id)) }

    /** Has the system ask whether to uninstall an app. */
    @JvmStatic
    fun uninstall(id: ByteArray?): Int {
        // Without the permission the system's question closes without a word.
        val permission = AppBridge.permissionStatus(Manifest.permission.REQUEST_DELETE_PACKAGES.toByteArray())
        if (permission != HostBridge.RESULT_OK) return HostBridge.RESULT_NO_PERMISSION
        return show { Intent(Intent.ACTION_DELETE, packageUri(id)) }
    }

    private fun packageUri(id: ByteArray?): Uri = Uri.fromParts("package", id.textOrEmpty(), null)

    private fun show(screen: (Activity) -> Intent?): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            activity.startActivity(screen(activity) ?: return@attempt HostBridge.RESULT_UNAVAILABLE)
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
