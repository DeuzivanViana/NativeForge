package io.nativeforge.feature.runner.bridge

import android.Manifest
import android.app.Activity
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import io.nativeforge.feature.runner.R

/** `nf/notify.h`: notifications of the program; a tap brings it back and is reported as an event. */
object NotifyBridge {

    private const val CHANNEL = "nativeforge.program"

    /** Keeps the program's numbers apart from notifications the app itself shows. */
    private const val TAG = "nativeforge.program"

    private const val EXTRA_TAPPED = "io.nativeforge.runner.NOTIFICATION"

    private const val PROMPT_CHECK_MS = 500L
    private const val PROMPT_CHECKS = 120

    private fun manager(context: Context) = context.getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager

    private fun createChannel(activity: Activity) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val name = activity.getString(R.string.runner_notification_channel)
        manager(activity).createNotificationChannel(NotificationChannel(CHANNEL, name, NotificationManager.IMPORTANCE_DEFAULT))
    }

    /** OK when notifications are shown, NO_PERMISSION when the user has to allow them ([request]). */
    @JvmStatic
    fun status(): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return if (manager(activity).areNotificationsEnabled()) HostBridge.RESULT_OK else HostBridge.RESULT_NO_PERMISSION
    }

    /** Asks the user to allow notifications where Android wants that (13 and newer) and posts the answer. */
    @JvmStatic
    fun request(id: Int): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        fun answer() = HostBridge.post(HostBridge.EVENT_PERMISSION, id, status(), "android.permission.POST_NOTIFICATIONS")
        if (status() == HostBridge.RESULT_OK || Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
            answer()
            return HostBridge.RESULT_OK
        }
        if (activity.applicationInfo.targetSdkVersion >= Build.VERSION_CODES.TIRAMISU) {
            return AppBridge.requestPermissions(id, Manifest.permission.POST_NOTIFICATIONS.toByteArray())
        }
        // Older targets (the IDE) cannot ask: Android shows its question when the app creates its
        // first channel, and tells nobody the answer. The question takes the window's focus.
        return HostBridge.onMain(failed = ::answer) { host ->
            createChannel(host)
            var checks = 0
            HostBridge.main.postDelayed(object : Runnable {
                override fun run() {
                    checks++
                    val closed = checks > 2 && host.hasWindowFocus()
                    if (status() != HostBridge.RESULT_NO_PERMISSION || closed || checks >= PROMPT_CHECKS) answer()
                    else HostBridge.main.postDelayed(this, PROMPT_CHECK_MS)
                }
            }, PROMPT_CHECK_MS)
        }
    }

    /**
     * Shows notification [id], or replaces it. [progress] is a percentage, -1 for none or -2 for a
     * bar without an end; [ongoing] ones cannot be swiped away.
     */
    @JvmStatic
    @Suppress("DEPRECATION")
    fun show(id: Int, title: ByteArray?, text: ByteArray?, progress: Int, ongoing: Boolean): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            createChannel(activity)
            if (status() != HostBridge.RESULT_OK) return@attempt HostBridge.RESULT_NO_PERMISSION
            val builder = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) Notification.Builder(activity, CHANNEL) else Notification.Builder(activity)
            builder.setSmallIcon(R.drawable.nativeforge_notification)
                .setContentTitle(title.text())
                .setContentText(text.text())
                .setStyle(Notification.BigTextStyle().bigText(text.text()))
                .setContentIntent(tapIntent(activity, id))
                .setAutoCancel(!ongoing)
                .setOngoing(ongoing)
                .setOnlyAlertOnce(progress != -1)
            if (progress != -1) builder.setProgress(100, progress.coerceIn(0, 100), progress < 0)
            manager(activity).notify(TAG, id, builder.build())
            HostBridge.RESULT_OK
        }
    }

    @JvmStatic
    fun cancel(id: Int): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        manager(activity).cancel(TAG, id)
        return HostBridge.RESULT_OK
    }

    /** Brings the running program to the front, or starts it again with what it was started with. */
    private fun tapIntent(activity: Activity, id: Int): PendingIntent {
        val intent = Intent(activity.intent)
            .setComponent(activity.componentName)
            .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
            .putExtra(EXTRA_TAPPED, id)
        return PendingIntent.getActivity(activity, id, intent, PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
    }

    /** Called by the hosts with the intent that started them and each later one. */
    internal fun onIntent(intent: Intent?) {
        if (intent == null || !intent.hasExtra(EXTRA_TAPPED)) return
        HostBridge.post(HostBridge.EVENT_NOTIFICATION, intent.getIntExtra(EXTRA_TAPPED, 0), HostBridge.RESULT_OK)
        intent.removeExtra(EXTRA_TAPPED)
    }
}
