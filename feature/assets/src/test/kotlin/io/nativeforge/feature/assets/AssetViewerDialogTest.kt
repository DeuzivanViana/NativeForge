package io.nativeforge.feature.assets

import android.app.Application
import android.content.ComponentName
import android.graphics.Color
import android.view.WindowManager.LayoutParams
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.core.view.WindowCompat
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.core.ui.theme.AppTheme
import io.nativeforge.core.ui.theme.NativeForgeTheme
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import java.io.File
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** The viewer has a window of its own, whose system bars must follow the app theme, not the phone's mode. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class)
class AssetViewerDialogTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Test
    @Config(qualifiers = "notnight")
    fun `system bars are dark with a dark theme on a phone in light mode`() =
        checkBars(AppTheme.entries.first { it.palette.isDark })

    @Test
    @Config(qualifiers = "night")
    fun `system bars are light with a light theme on a phone in dark mode`() =
        checkBars(AppTheme.entries.first { !it.palette.isDark })

    @Suppress("DEPRECATION") // The IDE targets API 28, where the bar colors still apply.
    private fun checkBars(theme: AppTheme) {
        // The library's manifest has no activity; register one for the test.
        val app = ApplicationProvider.getApplicationContext<Application>()
        shadowOf(app.packageManager).addActivityIfNotPresent(ComponentName(app, ComponentActivity::class.java))
        ActivityScenario.launch(ComponentActivity::class.java).onActivity { activity ->
            activity.setContent { NativeForgeTheme(theme = theme) { AssetViewerDialog(File("notes.unknown"), onDismiss = {}) } }
        }
        compose.waitForIdle()

        val window = ShadowDialog.getLatestDialog().window!!
        // The viewer's own background shows behind the bars, as in the activity's window.
        assertTrue(window.attributes.flags and LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS != 0)
        assertEquals(0, window.attributes.flags and LayoutParams.FLAG_DIM_BEHIND)
        assertEquals(LayoutParams.MATCH_PARENT, window.attributes.height)
        assertEquals(Color.TRANSPARENT, window.navigationBarColor)
        assertEquals(Color.TRANSPARENT, window.statusBarColor)
        assertFalse(window.isNavigationBarContrastEnforced)
        val icons = WindowCompat.getInsetsController(window, window.decorView)
        assertEquals(!theme.palette.isDark, icons.isAppearanceLightNavigationBars)
        assertEquals(!theme.palette.isDark, icons.isAppearanceLightStatusBars)
    }
}
