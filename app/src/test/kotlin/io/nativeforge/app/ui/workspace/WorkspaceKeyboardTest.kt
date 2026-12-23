package io.nativeforge.app.ui.workspace

import androidx.activity.ComponentActivity
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.core.graphics.Insets
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.testing.clickInSheet
import io.nativeforge.app.testing.launchComposeActivity
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.ui.theme.NativeForgeTheme
import kotlinx.coroutines.runBlocking
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import kotlin.test.assertTrue

/** The real workspace screen: the ⋮ menu opens the output panel, the keyboard's insets close it. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi")
class WorkspaceKeyboardTest {
    @get:Rule val compose = createEmptyComposeRule()

    private lateinit var activity: ComponentActivity

    @Before fun openProject() {
        UncaughtErrors.printInsteadOfExit()
        val app = ApplicationProvider.getApplicationContext<NativeForgeApplication>()
        val created = runBlocking { app.container.projectRepository.create("keyboard", ProjectTemplates.all.first { it.id == "console" }) }
        assertTrue(created is Outcome.Success, "$created")
        activity = launchComposeActivity {
            NativeForgeTheme { WorkspaceScreen("keyboard", onBack = {}, onOpenPackages = {}, onExport = {}, onOpenSettings = {}) }
        }
        compose.runOnUiThread { WindowCompat.setDecorFitsSystemWindows(activity.window, false) }
        settle()
    }

    private fun settle() = repeat(6) {
        compose.mainClock.advanceTimeBy(500)
        compose.waitForIdle()
    }

    private fun setKeyboard(visible: Boolean) {
        compose.runOnUiThread {
            val insets = WindowInsetsCompat.Builder()
                .setInsets(WindowInsetsCompat.Type.ime(), Insets.of(0, 0, 0, if (visible) 900 else 0))
                .setVisible(WindowInsetsCompat.Type.ime(), visible)
                .build()
            ViewCompat.dispatchApplyWindowInsets(activity.window.decorView, insets)
        }
        settle()
    }

    private fun toggleOutputFromMenu() {
        compose.onNodeWithContentDescription("More").performClick()
        settle()
        compose.onNodeWithText("Output panel").clickInSheet()
        settle()
    }

    private fun panel() = compose.onNodeWithContentDescription("Copy output")

    @Test fun `opening the keyboard closes the output opened from the menu`() {
        toggleOutputFromMenu()
        panel().assertExists()
        setKeyboard(true)
        panel().assertDoesNotExist()
        setKeyboard(false)
        toggleOutputFromMenu()
        panel().assertExists()
    }
}
