package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.Column
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import io.nativeforge.app.testing.launchComposeActivity
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.ui.theme.NativeForgeTheme
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import kotlin.test.assertEquals

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi", application = android.app.Application::class)
class BuildJobsFieldTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Test
    fun `picking a number and going back to automatic`() {
        val picked = mutableListOf<Int?>()
        launchComposeActivity { NativeForgeTheme { Column { BuildJobsField(jobs = 4, onJobs = { picked += it }, cores = 8) } } }
        compose.onNodeWithText("8").performClick()
        compose.onNodeWithText("Auto").performClick()
        assertEquals(listOf(8, null), picked)
    }

    @Test
    fun `the dialog saves the number and keeps one from a bigger phone`() {
        val config = ProjectConfig(name = "Demo", buildJobs = 64)
        var saved = config
        launchComposeActivity {
            NativeForgeTheme { BuildSettingsDialog(Project(File("/none"), config), onSave = { saved = it(saved) }, onDismiss = {}) }
        }
        compose.onNodeWithText("Save").performClick()
        assertEquals(64, saved.buildJobs)

        compose.onNodeWithText("1").performScrollTo().performClick()
        compose.onNodeWithText("Save").performClick()
        assertEquals(1, saved.buildJobs)
    }
}
