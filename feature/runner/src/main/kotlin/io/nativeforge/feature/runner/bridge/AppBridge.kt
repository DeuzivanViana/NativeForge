package io.nativeforge.feature.runner.bridge

import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.provider.Settings
import android.widget.Toast
import io.nativeforge.feature.runner.FileOpener

/** `nf/app.h`: messages, links, sharing and permissions. */
object AppBridge {

    @JvmStatic
    fun toast(text: ByteArray?, long: Boolean): Int = HostBridge.onMain { activity ->
        Toast.makeText(activity, text.textOrEmpty(), if (long) Toast.LENGTH_LONG else Toast.LENGTH_SHORT).show()
    }

    /** Opens a link in the app that handles it: `https:`, `geo:`, `mailto:`, `tel:`... */
    @JvmStatic
    fun openUrl(url: ByteArray?): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            activity.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url.textOrEmpty())))
            HostBridge.RESULT_OK
        }
    }

    @JvmStatic
    fun shareText(title: ByteArray?, text: ByteArray?): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            val intent = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text.textOrEmpty())
            title.text()?.let { intent.putExtra(Intent.EXTRA_SUBJECT, it) }
            activity.startActivity(Intent.createChooser(intent, title.text()))
            HostBridge.RESULT_OK
        }
    }

    /** "Open with" or "Share" for a file, through [FileOpener]. */
    @JvmStatic
    fun handOverFile(path: ByteArray?, mimeType: ByteArray?, share: Boolean): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        val file = path.textOrEmpty()
        val answer = if (share) FileOpener.share(activity, file, mimeType.text(), null) else FileOpener.open(activity, file, mimeType.text(), null)
        return when (answer) {
            FileOpener.OK -> HostBridge.RESULT_OK
            FileOpener.NO_APP -> HostBridge.RESULT_UNAVAILABLE
            else -> HostBridge.RESULT_FAILED
        }
    }

    /** OK when granted, NO_PERMISSION when the user can still grant it, UNAVAILABLE when the app does not declare it. */
    @JvmStatic
    fun permissionStatus(name: ByteArray?): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        val permission = name.textOrEmpty()
        if (activity.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) return HostBridge.RESULT_OK
        val declared = runCatching {
            activity.packageManager.getPackageInfo(activity.packageName, PackageManager.GET_PERMISSIONS).requestedPermissions
        }.getOrNull().orEmpty()
        return if (permission in declared) HostBridge.RESULT_NO_PERMISSION else HostBridge.RESULT_UNAVAILABLE
    }

    /** Asks for [names] (separated by commas) and posts one event: OK when at least one was granted. */
    @JvmStatic
    fun requestPermissions(id: Int, names: ByteArray?): Int {
        val list = names.textOrEmpty().split(',').map(String::trim).filter(String::isNotEmpty)
        if (list.isEmpty()) return HostBridge.RESULT_FAILED
        // One of a group is enough: Android lets the user give the approximate location only.
        fun answer() {
            val states = list.map { permissionStatus(it.toByteArray()) }
            val result = if (HostBridge.RESULT_OK in states) HostBridge.RESULT_OK else states.max()
            HostBridge.post(HostBridge.EVENT_PERMISSION, id, result, list.joinToString(","))
        }
        return HostBridge.onMain(failed = ::answer) { activity ->
            val missing = list.filter { activity.checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }
            if (missing.isEmpty()) answer() else HostFragment.of(activity).askPermissions(missing.toTypedArray(), ::answer)
        }
    }

    /** The system's page of this app, where a permission refused for good can be turned on. */
    @JvmStatic
    fun openSettings(): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            val page = Uri.fromParts("package", activity.packageName, null)
            activity.startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, page))
            HostBridge.RESULT_OK
        }
    }
}
