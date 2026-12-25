package io.nativeforge.app.ui.legal

import androidx.compose.ui.test.hasScrollToNodeAction
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithContentDescription
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performScrollToNode
import androidx.test.core.app.ActivityScenario
import io.nativeforge.app.MainActivity
import io.nativeforge.app.testing.UncaughtErrors
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowEnvironment

/** Settings › About › Licenses and Privacy, with the texts the app ships. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi")
class LegalScreensTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    /** Phones always have one; Android's "All files access" check on Home reads it. */
    @Before fun addSharedStorage() { ShadowEnvironment.addExternalDir("shared") }

    private fun waitFor(text: String) = compose.waitUntil(timeoutMillis = 30_000) {
        compose.onAllNodesWithText(text, substring = true).fetchSemanticsNodes().isNotEmpty()
    }

    private fun scrollTo(text: String) = compose.onNode(hasScrollToNodeAction()).performScrollToNode(hasText(text, substring = true))

    private fun back() {
        compose.onNodeWithContentDescription("Back").performClick()
        compose.waitForIdle()
    }

    @Test
    fun `Settings opens the license list, each license and the privacy text`() {
        ActivityScenario.launch(MainActivity::class.java).use {
            compose.waitUntil(timeoutMillis = 30_000) {
                compose.onAllNodesWithContentDescription("Settings").fetchSemanticsNodes().isNotEmpty()
            }
            compose.onNodeWithContentDescription("Settings").performClick()
            waitFor("Appearance")

            compose.onNodeWithText("Licenses").performScrollTo().performClick()
            waitFor("Sora Editor")
            compose.onNodeWithText("GNU General Public License 3.0 or later").performClick()
            waitFor("WITHOUT ANY WARRANTY")
            scrollTo("Additional permission under GNU GPL")
            scrollTo("TERMS AND CONDITIONS")
            back()

            waitFor("Sora Editor")
            scrollTo("Box2D")
            compose.onNodeWithText("Box2D", substring = true).performClick()
            waitFor("Erin Catto")
            back()
            waitFor("Box2D")
            back()

            waitFor("Privacy")
            compose.onNodeWithText("Privacy").performScrollTo().performClick()
            waitFor("no NativeForge server")
        }
    }
}
