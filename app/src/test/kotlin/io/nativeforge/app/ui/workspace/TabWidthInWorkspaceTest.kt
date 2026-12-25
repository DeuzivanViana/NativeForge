package io.nativeforge.app.ui.workspace

import android.os.Looper
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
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
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowEnvironment
import java.time.Duration
import kotlin.test.assertEquals

/** A project's own tab width on the real workspace screen, from the status bar to its files. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi")
class TabWidthInWorkspaceTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private fun waitUntil(condition: () -> Boolean) = compose.waitUntil(timeoutMillis = 30_000, condition = condition)

    private fun waitForText(text: String) = waitUntil { compose.onAllNodesWithText(text).fetchSemanticsNodes().isNotEmpty() }

    @Test
    fun `the open project gets its own width and Settings keep theirs`() {
        ShadowEnvironment.addExternalDir("shared")
        val container = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container
        val project = runBlocking { container.projectRepository.create("Demo", ProjectTemplates.all.first()) }.getOrNull()!!
        fun widths() = ProjectIndentation.sourceFiles(project.root)
            .mapNotNull { Indent.detectWidth(it.readText().lineSequence()) }.toSet()
        assertEquals(setOf(4), widths())

        ActivityScenario.launch(MainActivity::class.java).use {
            waitForText("Demo")
            compose.onAllNodesWithText("Demo").onFirst().performClick()
            waitForText("Spaces: 4")
            compose.onNodeWithText("Spaces: 4").performClick()
            waitForText("Same as Settings")
            compose.onNodeWithText("2 spaces").performClick()
            compose.onNodeWithText("Apply").performClick()
            waitForText("Spaces: 2")
            // The shown file is saved by the auto save, a moment after the change.
            waitUntil {
                shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(1))
                widths() == setOf(2)
            }
        }
        assertEquals(4, container.settings.settings.value.editor.tabWidth)
        assertEquals(2, runBlocking { container.projectRepository.open("Demo") }.getOrNull()!!.config.tabWidth)
    }
}
