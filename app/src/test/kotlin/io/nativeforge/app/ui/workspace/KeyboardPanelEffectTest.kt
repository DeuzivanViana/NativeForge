package io.nativeforge.app.ui.workspace

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import io.nativeforge.app.testing.launchComposeActivity
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** The output panel and the on-screen keyboard take turns ([KeyboardPanelEffect]). */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = android.app.Application::class)
class KeyboardPanelEffectTest {
    @get:Rule val compose = createEmptyComposeRule()

    private var enabled by mutableStateOf(true)
    private var keyboard by mutableStateOf(false)
    private var panel by mutableStateOf(false)
    private var dialog by mutableStateOf(false)

    private fun start() {
        launchComposeActivity {
            KeyboardPanelEffect(enabled, keyboard, panel, dialog, onHidePanel = { panel = false }, onHideKeyboard = { keyboard = false })
        }
        compose.waitForIdle()
    }

    private fun step(change: () -> Unit) {
        compose.runOnIdle(change)
        compose.waitForIdle()
    }

    @Test fun `opening the keyboard closes the panel`() {
        start()
        step { panel = true }
        assertTrue(panel)
        step { keyboard = true }
        assertFalse(panel)
        assertTrue(keyboard)
    }

    @Test fun `the panel can be opened again and closes at the next keyboard`() {
        start()
        repeat(2) {
            step { panel = true }
            step { keyboard = true }
            assertFalse(panel)
            step { keyboard = false }
            assertFalse(panel)
        }
    }

    @Test fun `a build started while typing shows the panel and closes the keyboard`() {
        start()
        step { keyboard = true }
        step { panel = true }
        assertTrue(panel)
        assertFalse(keyboard)
    }

    @Test fun `turned off, both stay open`() {
        enabled = false
        start()
        step { panel = true }
        step { keyboard = true }
        assertTrue(panel && keyboard)
        step { panel = false }
        step { panel = true }
        assertTrue(panel && keyboard)
    }

    @Test fun `the keyboard of a dialog leaves the panel alone, also when the dialog closes first`() {
        start()
        step { panel = true }
        step { dialog = true }
        step { keyboard = true }
        step { dialog = false }
        assertTrue(panel)
        step { keyboard = false }
        assertTrue(panel)
    }
}
