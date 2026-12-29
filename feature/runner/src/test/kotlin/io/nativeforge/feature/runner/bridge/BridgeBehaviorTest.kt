package io.nativeforge.feature.runner.bridge

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.app.AppOpsManager
import android.app.NotificationManager
import android.content.ClipboardManager
import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.database.Cursor
import android.database.MatrixCursor
import android.net.Uri
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.os.Process
import android.provider.OpenableColumns
import android.speech.RecognizerIntent
import android.view.View
import android.view.WindowManager
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import org.robolectric.shadows.ShadowEnvironment
import java.io.File
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** The bridge as the C library uses it: requests in, events out, on Robolectric's Android. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class BridgeBehaviorTest {

    private class Received(val type: Int, val id: Int, val result: Int, val values: List<Int>, val text: String)

    private lateinit var activity: Activity

    private fun next(): Received? {
        shadowOf(Looper.getMainLooper()).idle()
        val numbers = IntArray(8)
        val text = HostBridge.nextEvent(numbers) ?: return null
        return Received(numbers[0], numbers[1], numbers[2], numbers.drop(3), String(text))
    }

    /** Files are copied on a thread: give it a moment. */
    private fun awaitNext(): Received {
        repeat(200) {
            next()?.let { return it }
            Thread.sleep(10)
        }
        error("no event arrived")
    }

    private fun idle() = shadowOf(Looper.getMainLooper()).idle()

    private fun answerScreen(result: Int, data: Intent?): Intent {
        idle()
        val started = shadowOf(activity).nextStartedActivityForResult
        shadowOf(activity).receiveResult(started.intent, result, data)
        return started.intent
    }

    @Before
    fun start() {
        activity = Robolectric.buildActivity(Activity::class.java).setup().get()
        HostBridge.attach(activity)
        while (next() != null) Unit
    }

    @Test
    fun `text typed in a dialog arrives once, emoji included`() {
        assertEquals(HostBridge.RESULT_OK, DialogBridge.input(7, "Título".toByteArray(), null, "📷 olá".toByteArray(), 0))
        idle()
        val dialog = ShadowDialog.getLatestDialog() as AlertDialog
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).performClick()
        val event = assertNotNull(next())
        assertEquals(HostBridge.EVENT_DIALOG, event.type)
        assertEquals(7, event.id)
        assertEquals(HostBridge.RESULT_OK, event.result)
        assertEquals("📷 olá", event.text)
        assertNull(next())
    }

    @Test
    fun `closing a dialog with Back is a cancel`() {
        DialogBridge.message(3, "T".toByteArray(), "M".toByteArray(), null, "No".toByteArray())
        idle()
        ShadowDialog.getLatestDialog().cancel()
        assertEquals(HostBridge.RESULT_CANCELLED, assertNotNull(next()).result)
        assertNull(next())
    }

    @Test
    fun `a chosen item comes with its index`() {
        DialogBridge.choose(4, null, "one\ntwo\nthree".toByteArray())
        idle()
        shadowOf(ShadowDialog.getLatestDialog() as AlertDialog).clickOnItem(2)
        val event = assertNotNull(next())
        assertEquals(2, event.values[0])
        assertEquals("three", event.text)
    }

    @Test
    fun `a date is answered with months from 1 to 12`() {
        DialogBridge.date(5, 2026, 12, 24)
        idle()
        (ShadowDialog.getLatestDialog() as AlertDialog).getButton(AlertDialog.BUTTON_POSITIVE).performClick()
        assertEquals(listOf(2026, 12, 24), assertNotNull(next()).values.take(3))
    }

    @Test
    fun `a picked file is copied under a safe name`() {
        Robolectric.setupContentProvider(EvilProvider::class.java, "evil")
        FilesBridge.pick(9, "text/plain".toByteArray())
        val intent = answerScreen(Activity.RESULT_OK, Intent().setData(Uri.parse("content://evil/1")))
        assertEquals(Intent.ACTION_OPEN_DOCUMENT, intent.action)
        assertEquals("text/plain", intent.type)
        val event = awaitNext()
        assertEquals(HostBridge.RESULT_OK, event.result)
        val copy = File(event.text)
        assertEquals("payload", copy.readText())
        assertEquals("escaped.txt", copy.name)
        assertTrue(copy.canonicalPath.startsWith(activity.cacheDir.canonicalPath + File.separator))
    }

    @Test
    fun `closing the picker or the dictation is a cancel`() {
        FilesBridge.pick(1, null)
        answerScreen(Activity.RESULT_CANCELED, null)
        assertEquals(HostBridge.RESULT_CANCELLED, assertNotNull(next()).result)
        SpeechBridge.listen(2, null, null)
        answerScreen(Activity.RESULT_CANCELED, null)
        assertEquals(HostBridge.RESULT_CANCELLED, assertNotNull(next()).result)
    }

    @Test
    fun `dictation gives the best guess`() {
        SpeechBridge.listen(2, "Say it".toByteArray(), "pt-BR".toByteArray())
        val intent = answerScreen(
            Activity.RESULT_OK,
            Intent().putStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS, arrayListOf("um tucano", "um tu cano")),
        )
        assertEquals("pt-BR", intent.getStringExtra(RecognizerIntent.EXTRA_LANGUAGE))
        val event = assertNotNull(next())
        assertEquals(HostBridge.EVENT_HEARD, event.type)
        assertEquals("um tucano", event.text)
    }

    @Test
    fun `a notification brings the program back and says which one was tapped`() {
        assertEquals(HostBridge.RESULT_OK, NotifyBridge.show(42, "Title".toByteArray(), "Text".toByteArray(), -1, false))
        val manager = activity.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        val shown = manager.activeNotifications.single()
        assertEquals(42, shown.id)
        val tap = shadowOf(shown.notification.contentIntent)
        assertTrue(tap.isImmutable)
        assertEquals(activity.componentName, tap.savedIntent.component)
        NotifyBridge.onIntent(tap.savedIntent)
        val event = assertNotNull(next())
        assertEquals(HostBridge.EVENT_NOTIFICATION, event.type)
        assertEquals(42, event.id)
        // The same intent, seen again after a rotation, is not a second tap.
        NotifyBridge.onIntent(tap.savedIntent)
        assertNull(next())
        NotifyBridge.cancel(42)
        assertEquals(0, manager.activeNotifications.size)
    }

    @Test
    fun `permissions tell undeclared from not granted yet`() {
        val app = shadowOf(RuntimeEnvironment.getApplication())
        val camera = Manifest.permission.CAMERA
        assertEquals(HostBridge.RESULT_UNAVAILABLE, AppBridge.permissionStatus(camera.toByteArray()))
        val info = shadowOf(activity.packageManager).getInternalMutablePackageInfo(activity.packageName)
        info.requestedPermissions = arrayOf(camera)
        info.requestedPermissionsFlags = intArrayOf(0)
        assertEquals(HostBridge.RESULT_NO_PERMISSION, AppBridge.permissionStatus(camera.toByteArray()))
        app.grantPermissions(camera)
        assertEquals(HostBridge.RESULT_OK, AppBridge.permissionStatus(camera.toByteArray()))
        AppBridge.requestPermissions(6, camera.toByteArray())
        assertEquals(HostBridge.RESULT_OK, assertNotNull(next()).result)
    }

    private fun declare(vararg permissions: String) {
        val info = shadowOf(activity.packageManager).getInternalMutablePackageInfo(activity.packageName)
        info.requestedPermissions = arrayOf(*permissions)
        info.requestedPermissionsFlags = IntArray(permissions.size)
    }

    @Test
    fun `all files access is a switch in the settings, looked at when the user is back`() {
        activity.applicationInfo.targetSdkVersion = 34
        ShadowEnvironment.addExternalDir("shared")
        fun turnSwitch(mode: Int) = shadowOf(activity.getSystemService(AppOpsManager::class.java))
            .setMode("android:manage_external_storage", Process.myUid(), activity.packageName, mode)
        turnSwitch(AppOpsManager.MODE_ERRORED)
        assertEquals(HostBridge.RESULT_UNAVAILABLE, StorageBridge.access())
        declare(Manifest.permission.MANAGE_EXTERNAL_STORAGE)
        assertEquals(HostBridge.RESULT_NO_PERMISSION, StorageBridge.access())
        assertEquals(HostBridge.RESULT_OK, StorageBridge.requestAccess(11))
        turnSwitch(AppOpsManager.MODE_ALLOWED)
        val intent = answerScreen(Activity.RESULT_CANCELED, null)
        assertEquals("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION", intent.action)
        assertEquals("package:" + activity.packageName, intent.dataString)
        val event = assertNotNull(next())
        assertEquals(HostBridge.EVENT_PERMISSION, event.type)
        assertEquals(11, event.id)
        assertEquals(HostBridge.RESULT_OK, event.result)
        assertEquals(HostBridge.RESULT_OK, StorageBridge.access())
    }

    @Test
    @Config(sdk = [28])
    fun `older phones ask for the storage permissions`() {
        declare(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE)
        assertEquals(HostBridge.RESULT_NO_PERMISSION, StorageBridge.access())
        shadowOf(RuntimeEnvironment.getApplication()).grantPermissions(Manifest.permission.READ_EXTERNAL_STORAGE)
        assertEquals(HostBridge.RESULT_OK, StorageBridge.access())
    }

    @Test
    fun `volumes come as three fields each`() {
        val fields = String(assertNotNull(StorageBridge.volumes())).split('\u0000')
        assertEquals(1, fields.size % 3, "a zero byte ends every field")
    }

    @Test
    fun `a file that is no package is refused, not a crash`() {
        val file = File(activity.cacheDir, "broken.apk").apply { writeText("not a zip") }
        assertNull(PackageBridge.read(file.path.toByteArray()))
        assertEquals(HostBridge.RESULT_FAILED, PackageBridge.saveIcon(file.path.toByteArray(), "x.png".toByteArray(), 64))
        assertEquals(HostBridge.RESULT_FAILED, PackageBridge.install((file.path + ".gone").toByteArray()))
    }

    @Test
    fun `installed apps come as ten fields each, with every part of their APK`() {
        val app = PackageInfo().apply {
            packageName = "org.example.notes"
            versionName = "1.2"
            lastUpdateTime = 5_000
            applicationInfo = ApplicationInfo().apply {
                packageName = "org.example.notes"
                name = "Notes"
                sourceDir = "/data/app/notes/base.apk"
                splitSourceDirs = arrayOf("/data/app/notes/split_pt.apk")
            }
        }
        shadowOf(activity.packageManager).installPackage(app)
        val fields = String(assertNotNull(PackageBridge.installed())).split('\u0000')
        assertEquals(1, fields.size % 10, "a zero byte ends every field")
        val notes = fields.chunked(10).single { it.getOrNull(1) == "org.example.notes" }
        assertEquals(listOf("/data/app/notes/base.apk", "2", "0", "5"), notes.drop(6))
        assertEquals("/data/app/notes/base.apk\u0000/data/app/notes/split_pt.apk\u0000", String(assertNotNull(PackageBridge.parts("org.example.notes".toByteArray()))))
        assertNull(PackageBridge.parts("org.example.gone".toByteArray()))
        assertEquals(HostBridge.RESULT_UNAVAILABLE, PackageBridge.open("org.example.notes".toByteArray()), "it has no screen")
    }

    @Test
    fun `uninstalling needs the permission and asks the user`() {
        val id = "org.example.notes".toByteArray()
        assertEquals(HostBridge.RESULT_NO_PERMISSION, PackageBridge.uninstall(id))
        shadowOf(RuntimeEnvironment.getApplication()).grantPermissions(Manifest.permission.REQUEST_DELETE_PACKAGES)
        assertEquals(HostBridge.RESULT_OK, PackageBridge.uninstall(id))
        val intent = shadowOf(activity).nextStartedActivity
        assertEquals(Intent.ACTION_DELETE to "package:org.example.notes", intent.action to intent.dataString)
    }

    @Test
    fun `no keyboard covers nothing`() {
        assertEquals(0, DeviceBridge.keyboardHeight())
    }

    @Test
    fun `system bars come back with icons that fit the color behind them`() {
        assertEquals(HostBridge.RESULT_OK, DeviceBridge.systemBars(true, 0xF7F6F4))
        shadowOf(Looper.getMainLooper()).idle()
        val light = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
        @Suppress("DEPRECATION")
        assertEquals(light, activity.window.decorView.systemUiVisibility and light)
        assertEquals(HostBridge.RESULT_OK, DeviceBridge.systemBars(true, 0x111111))
        shadowOf(Looper.getMainLooper()).idle()
        @Suppress("DEPRECATION")
        assertEquals(0, activity.window.decorView.systemUiVisibility and light)
        assertEquals(0, activity.window.attributes.flags and WindowManager.LayoutParams.FLAG_FULLSCREEN)
    }

    @Test
    fun `downloads only take HTTPS and answer for what does not exist`() {
        val out = LongArray(2)
        assertEquals(HostBridge.RESULT_FAILED, NetBridge.open("http://example.com/file".toByteArray(), out))
        assertEquals(HostBridge.RESULT_FAILED, NetBridge.open("no address".toByteArray(), out))
        assertEquals(-2, NetBridge.read(99, ByteArray(8)))
        NetBridge.close(99)
    }

    @Test
    fun `clipboard and battery answer at once`() {
        ClipboardBridge.set("café ☕".toByteArray())
        assertEquals("café ☕", String(assertNotNull(ClipboardBridge.get())))
        val manager = activity.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        assertEquals("café ☕", manager.primaryClip?.getItemAt(0)?.text)
    }

    @Test
    fun `an app nobody has is unavailable, not a crash`() {
        shadowOf(RuntimeEnvironment.getApplication()).checkActivities(true)
        assertEquals(HostBridge.RESULT_UNAVAILABLE, AppBridge.openUrl("nothing:here".toByteArray()))
        SpeechBridge.listen(8, null, null)
        assertEquals(HostBridge.RESULT_UNAVAILABLE, assertNotNull(next()).result)
    }

    @Test
    fun `events beyond the limit drop the oldest`() {
        repeat(300) { HostBridge.post(HostBridge.EVENT_SPOKEN, it, HostBridge.RESULT_OK) }
        assertEquals(44, assertNotNull(next()).id)
    }

    /** A document provider whose file name tries to leave the folder. */
    class EvilProvider : ContentProvider() {
        override fun onCreate() = true

        override fun query(uri: Uri, projection: Array<String>?, selection: String?, args: Array<String>?, order: String?): Cursor =
            MatrixCursor(arrayOf(OpenableColumns.DISPLAY_NAME)).apply { addRow(arrayOf("../../files/escaped.txt")) }

        override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor {
            val file = File.createTempFile("evil", null).apply { writeText("payload") }
            return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY)
        }

        override fun getType(uri: Uri): String? = null
        override fun insert(uri: Uri, values: ContentValues?): Uri? = null
        override fun delete(uri: Uri, selection: String?, args: Array<String>?) = 0
        override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<String>?) = 0
    }
}
