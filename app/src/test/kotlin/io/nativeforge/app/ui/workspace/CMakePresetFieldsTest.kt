package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.Column
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import io.nativeforge.app.testing.launchComposeActivity
import io.nativeforge.core.ui.theme.NativeForgeTheme
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import kotlin.test.assertEquals

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi", application = android.app.Application::class)
class CMakePresetFieldsTest {
    @get:Rule val compose = createEmptyComposeRule()
    @get:Rule val folder = TemporaryFolder()

    private var preset by mutableStateOf("")
    private var release by mutableStateOf("")

    private fun show(root: File) {
        launchComposeActivity {
            NativeForgeTheme { Column { CMakePresetFields(root, preset, { preset = it }, release, { release = it }) } }
        }
    }

    private fun count(text: String) = compose.onAllNodesWithText(text).fetchSemanticsNodes().size

    @Test fun `picks a preset for debug and one for release builds`() {
        File(folder.root, "CMakePresets.json").writeText(
            """{"version": 3, "configurePresets": [{"name": "base", "hidden": true}, {"name": "dev"}, {"name": "ship"}]}""",
        )
        show(folder.root)
        compose.waitUntil(5_000) { count("dev") == 1 }
        assertEquals(0, count("base"))
        assertEquals(0, count("Preset for release builds"))
        compose.onNodeWithText("dev").performClick()
        compose.waitUntil(5_000) { count("Preset for release builds") == 1 }
        assertEquals("dev", preset)
        compose.onAllNodesWithText("ship")[1].performClick()
        compose.waitForIdle()
        assertEquals("ship", release)
    }

    @Test fun `projects without a presets file show nothing`() {
        show(folder.root)
        compose.waitForIdle()
        assertEquals(0, count("CMake preset"))
    }
}
