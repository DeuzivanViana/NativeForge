package io.nativeforge.app.ui.workspace

import androidx.compose.ui.test.assertIsOff
import androidx.compose.ui.test.assertIsOn
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.core.view.WindowCompat
import io.nativeforge.app.ui.workspace.commands.WorkspaceCommand
import io.nativeforge.core.ui.theme.AppTheme
import io.nativeforge.core.ui.theme.NativeForgeTheme
import io.nativeforge.app.testing.clickInSheet
import io.nativeforge.app.testing.launchComposeActivity
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi", application = android.app.Application::class)
class WorkspaceMenuTest {
    @get:Rule val compose = createEmptyComposeRule()

    private fun WorkspaceMenu.commands() = (quick + groups.flatMap { it.entries }).map { it.command }

    @Test fun `each command is listed once`() {
        val commands = workspaceMenu(WorkspaceUiState(), hasTargets = true).commands()
        assertEquals(commands.distinct(), commands)
    }

    @Test fun `programs and tests are only listed for projects that have them`() {
        val targets = listOf(WorkspaceCommand.CHOOSE_PROGRAM, WorkspaceCommand.RUN_TESTS)
        assertTrue(workspaceMenu(WorkspaceUiState(), hasTargets = true).commands().containsAll(targets))
        assertFalse(workspaceMenu(WorkspaceUiState(), hasTargets = false).commands().any { it in targets })
    }

    @Test fun `every entry of the sheet runs its command and closes the menu`() {
        val ran = mutableListOf<WorkspaceCommand>()
        var closed = 0
        val menu = workspaceMenu(WorkspaceUiState(panelVisible = true), hasTargets = true)
        lateinit var labels: Map<WorkspaceCommand, String>
        launchComposeActivity {
            labels = (menu.quick + menu.groups.flatMap { it.entries }).associate { it.command to androidx.compose.ui.res.stringResource(it.label) }
            NativeForgeTheme { WorkspaceMenuSheet(menu, onCommand = { ran += it }, onDismiss = { closed++ }) }
        }
        compose.waitForIdle()
        menu.commands().forEach { compose.onNodeWithText(labels.getValue(it)).clickInSheet() }
        compose.onNodeWithText("Search commands").clickInSheet()
        assertEquals(menu.commands() + WorkspaceCommand.COMMAND_PALETTE, ran)
        assertEquals(ran.size, closed)
        compose.onNodeWithText("Output panel").assertIsOn()
        compose.onNodeWithText("Split editor").assertIsOff()
    }

    @Test
    @Config(qualifiers = "+notnight")
    fun `system bar icons follow the app theme on a phone in light mode`() {
        val theme = AppTheme.entries.first { it.palette.isDark }
        launchComposeActivity {
            NativeForgeTheme(theme = theme) { WorkspaceMenuSheet(workspaceMenu(WorkspaceUiState(), hasTargets = true), onCommand = {}, onDismiss = {}) }
        }
        compose.waitForIdle()
        val window = ShadowDialog.getLatestDialog().window!!
        val icons = WindowCompat.getInsetsController(window, window.decorView)
        assertFalse(icons.isAppearanceLightNavigationBars)
        assertFalse(icons.isAppearanceLightStatusBars)
    }
}
