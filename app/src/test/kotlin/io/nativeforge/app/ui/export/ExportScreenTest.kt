package io.nativeforge.app.ui.export

import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.app.testing.launchComposeActivity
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

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w360dp-h800dp-xxhdpi")
class ExportScreenTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private fun waitFor(text: String) = compose.waitUntil(timeoutMillis = 30_000) {
        compose.onAllNodesWithText(text).fetchSemanticsNodes().isNotEmpty()
    }

    @Test
    fun `the Android Studio project keeps the app's settings and leaves the signing key to the computer`() {
        val projects = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container.projectRepository
        val project = runBlocking { projects.create("Rock", ProjectTemplates.all.first { it.id == "sdl3" }) as Outcome.Success }.value
        launchComposeActivity { NativeForgeTheme { ExportScreen(project.key, onBack = {}) } }
        waitFor("SIGNING KEY")

        compose.onNodeWithText("Android Studio project").performClick()
        waitFor("Export project")
        compose.onNodeWithText("APP").assertExists()
        compose.onNodeWithText("PERMISSIONS").assertExists()
        compose.onNodeWithText("SIGNING KEY").assertDoesNotExist()
    }
}
