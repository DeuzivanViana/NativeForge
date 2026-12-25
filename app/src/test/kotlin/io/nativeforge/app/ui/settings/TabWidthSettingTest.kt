package io.nativeforge.app.ui.settings

import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithContentDescription
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.MainActivity
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.project.ProjectIndentation
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.runBlocking
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowEnvironment
import kotlin.test.assertEquals

/** Choosing a tab width on the real Settings screen, up to the files of a project that already existed. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi")
class TabWidthSettingTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private fun waitForText(text: String) = compose.waitUntil(timeoutMillis = 30_000) {
        compose.onAllNodesWithText(text, substring = true).fetchSemanticsNodes().isNotEmpty()
    }

    @Test
    fun `a new tab width is offered to the existing projects`() {
        ShadowEnvironment.addExternalDir("shared")
        val projects = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container.projectRepository
        val project = runBlocking { projects.create("Demo", ProjectTemplates.all.first()) }.getOrNull()!!
        fun widths() = ProjectIndentation.sourceFiles(project.root)
            .mapNotNull { Indent.detectWidth(it.readText().lineSequence()) }.toSet()
        assertEquals(setOf(4), widths())

        ActivityScenario.launch(MainActivity::class.java).use {
            compose.waitUntil(timeoutMillis = 30_000) {
                compose.onAllNodesWithContentDescription("Settings").fetchSemanticsNodes().isNotEmpty()
            }
            compose.onAllNodesWithContentDescription("Settings").onFirst().performClick()
            waitForText("Apply to existing projects")
            compose.onNodeWithText("2 spaces").performScrollTo().performClick()
            waitForText("Apply to all")
            compose.onNodeWithText("Apply to all").performClick()
            waitForText("Indentation set to 2 spaces")
            assertEquals(setOf(2), widths())
        }
    }
}
