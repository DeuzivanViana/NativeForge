package io.nativeforge.core.ui.component

import android.graphics.Color
import android.os.Build
import android.view.Window
import android.view.WindowManager.LayoutParams
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.window.DialogWindowProvider
import androidx.core.view.WindowCompat
import io.nativeforge.core.ui.theme.LocalAppPalette

/**
 * A dialog that covers the whole screen, also behind the system bars: [content] pads for them.
 *
 * A dialog has a window of its own, which starts with the bar colors of the activity's XML theme
 * instead of the ones the activity set later. Xiaomi phones in light mode showed a white navigation
 * bar for that window, but not for the activity's: this one gets the same bars as the activity.
 */
@Composable
fun FullScreenDialog(onDismiss: () -> Unit, content: @Composable () -> Unit) {
    Dialog(onDismissRequest = onDismiss, properties = DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false)) {
        val window = dialogWindow()
        SideEffect { window?.drawBehindSystemBars() }
        SystemBarIconsFollowTheme()
        Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background, content = content)
    }
}

/**
 * Makes the system bar icons of the dialog or bottom sheet around this content readable on the app
 * theme. Material's bottom sheet picks them from the phone's light or dark mode instead.
 */
@Composable
fun SystemBarIconsFollowTheme() {
    val window = dialogWindow()
    val dark = LocalAppPalette.current.isDark
    SideEffect {
        if (window == null) return@SideEffect
        WindowCompat.getInsetsController(window, window.decorView).apply {
            isAppearanceLightStatusBars = !dark
            isAppearanceLightNavigationBars = !dark
        }
    }
}

/** The window of the dialog or bottom sheet this is called in, null outside of one. */
@Composable
private fun dialogWindow(): Window? = (LocalView.current.parent as? DialogWindowProvider)?.window

/** The window state that `enableEdgeToEdge` with transparent bars gives an activity. */
@Suppress("DEPRECATION") // For Android 14 and older: newer ones ignore the colors and always draw behind the bars.
private fun Window.drawBehindSystemBars() {
    addFlags(LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS)
    // Nothing of the screen below is visible, so there is nothing to dim.
    clearFlags(LayoutParams.FLAG_DIM_BEHIND)
    statusBarColor = Color.TRANSPARENT
    navigationBarColor = Color.TRANSPARENT
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
        isStatusBarContrastEnforced = false
        isNavigationBarContrastEnforced = false
    }
}
