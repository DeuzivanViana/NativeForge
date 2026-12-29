package io.nativeforge.feature.runner.bridge

import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Rect
import android.hardware.camera2.CameraAccessException
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.BatteryManager
import android.os.Build
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import androidx.core.view.WindowCompat
import java.util.Locale

/** `nf/device.h`: battery, network, torch, screen, theme and names. */
object DeviceBridge {

    /** The least part of the window's height that a keyboard takes. */
    private const val SMALLEST_KEYBOARD = 0.15f

    /** From this luminance on, dark icons are easier to see than white ones. */
    private const val LIGHT = 0.35f

    // Values of nf_network in nf/device.h.
    private const val NETWORK_NONE = 0
    private const val NETWORK_WIFI = 1
    private const val NETWORK_MOBILE = 2
    private const val NETWORK_ETHERNET = 3
    private const val NETWORK_OTHER = 4

    // Fields of info().
    private const val INFO_MANUFACTURER = 0
    private const val INFO_MODEL = 1
    private const val INFO_ANDROID_VERSION = 2
    private const val INFO_LANGUAGE = 3
    private const val INFO_APP_NAME = 4

    /** Pixels at the bottom of the window that the on-screen keyboard covers; 0 while it is hidden. */
    @JvmStatic
    fun keyboardHeight(): Int {
        val window = HostBridge.activity()?.window?.decorView ?: return 0
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return window.rootWindowInsets?.getInsets(WindowInsets.Type.ime())?.bottom ?: 0
        }
        // Older versions only tell what is left to see. A small part is the navigation bar, not a keyboard.
        val visible = Rect().also(window::getWindowVisibleDisplayFrame)
        val covered = window.height - visible.bottom
        return if (visible.bottom > 0 && covered > window.height * SMALLEST_KEYBOARD) covered else 0
    }

    /**
     * Shows or hides the status and navigation bars. [color] is what the program has behind them, as 0xRRGGBB: the
     * bars get it where the program does not reach under them, and their icons are dark on a light one.
     */
    @JvmStatic
    @Suppress("DEPRECATION") // The new ways begin with Android 11, and colors are only ignored from 15 on.
    fun systemBars(shown: Boolean, color: Int): Int = HostBridge.onMain { activity ->
        val window = activity.window
        val background = color or Color.BLACK
        val isLight = Color.luminance(background) > LIGHT
        if (shown) window.clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN)
        window.addFlags(WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS)
        window.statusBarColor = background
        window.navigationBarColor = background
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) window.isNavigationBarContrastEnforced = false
        val bars = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR or View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
        val hiding = View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
        // Up to Android 14 the program lies between the bars, and under them only while they are hidden.
        WindowCompat.setDecorFitsSystemWindows(window, shown)
        var flags = window.decorView.systemUiVisibility and (bars or hiding).inv()
        if (isLight) flags = flags or bars
        if (!shown) flags = flags or hiding
        window.decorView.systemUiVisibility = flags
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val controller = window.insetsController ?: return@onMain
            val light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or
                WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS
            controller.setSystemBarsAppearance(if (isLight) light else 0, light)
            if (shown) controller.show(WindowInsets.Type.systemBars()) else controller.hide(WindowInsets.Type.systemBars())
        }
    }

    /** Writes the charge in percent, 1 while charging, and the temperature in tenths of a degree Celsius. */
    @JvmStatic
    fun battery(out: IntArray): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            // The last broadcast is kept by the system: no receiver is registered.
            val state = activity.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
                ?: return@attempt HostBridge.RESULT_UNAVAILABLE
            val level = state.getIntExtra(BatteryManager.EXTRA_LEVEL, -1)
            val scale = state.getIntExtra(BatteryManager.EXTRA_SCALE, 100)
            if (level < 0 || scale <= 0) return@attempt HostBridge.RESULT_UNAVAILABLE
            out[0] = level * 100 / scale
            out[1] = if (state.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0) 1 else 0
            out[2] = state.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0)
            HostBridge.RESULT_OK
        }
    }

    /** Writes the kind of network and 1 when it is metered. Needs ACCESS_NETWORK_STATE. */
    @JvmStatic
    fun network(out: IntArray): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            val manager = activity.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
                ?: return@attempt HostBridge.RESULT_UNAVAILABLE
            val capabilities = manager.getNetworkCapabilities(manager.activeNetwork)
            out[0] = when {
                capabilities == null -> NETWORK_NONE
                capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) -> NETWORK_WIFI
                capabilities.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) -> NETWORK_MOBILE
                capabilities.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) -> NETWORK_ETHERNET
                else -> NETWORK_OTHER
            }
            out[1] = if (capabilities != null && manager.isActiveNetworkMetered) 1 else 0
            HostBridge.RESULT_OK
        }
    }

    /** Turns the camera's light on or off. Needs no permission; it fails while a camera is in use. */
    @JvmStatic
    fun torch(on: Boolean): Int {
        val activity = HostBridge.activity() ?: return HostBridge.RESULT_UNAVAILABLE
        return HostBridge.attempt {
            val manager = activity.getSystemService(Context.CAMERA_SERVICE) as? CameraManager
                ?: return@attempt HostBridge.RESULT_UNAVAILABLE
            try {
                val camera = manager.cameraIdList.firstOrNull {
                    manager.getCameraCharacteristics(it).get(CameraCharacteristics.FLASH_INFO_AVAILABLE) == true
                } ?: return@attempt HostBridge.RESULT_UNAVAILABLE
                manager.setTorchMode(camera, on)
                HostBridge.RESULT_OK
            } catch (_: CameraAccessException) {
                HostBridge.RESULT_FAILED
            }
        }
    }

    /** Brightness of this program's window from 0 to 1; below 0 goes back to the user's setting. */
    @JvmStatic
    fun brightness(level: Float): Int = HostBridge.onMain { activity ->
        val attributes = activity.window.attributes
        attributes.screenBrightness = if (level < 0) WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE else level.coerceAtMost(1f)
        activity.window.attributes = attributes
    }

    @JvmStatic
    fun keepScreenOn(on: Boolean): Int = HostBridge.onMain { activity ->
        val flag = WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
        if (on) activity.window.addFlags(flag) else activity.window.clearFlags(flag)
    }

    @JvmStatic
    fun darkTheme(): Boolean {
        val activity = HostBridge.activity() ?: return false
        return activity.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
    }

    /** One of the `INFO_` texts, or null for an unknown [field]. */
    @JvmStatic
    fun info(field: Int): ByteArray? = when (field) {
        INFO_MANUFACTURER -> Build.MANUFACTURER
        INFO_MODEL -> Build.MODEL
        INFO_ANDROID_VERSION -> Build.VERSION.RELEASE
        INFO_LANGUAGE -> Locale.getDefault().toLanguageTag()
        INFO_APP_NAME -> HostBridge.activity()?.let { it.applicationInfo.loadLabel(it.packageManager).toString() }
        else -> null
    }?.toByteArray()
}
