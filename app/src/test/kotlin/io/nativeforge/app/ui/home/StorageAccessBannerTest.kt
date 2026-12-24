package io.nativeforge.app.ui.home

import android.app.AppOpsManager
import android.app.Application
import android.os.Process
import android.provider.Settings
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.lifecycle.Lifecycle
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.MainActivity
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.testing.UncaughtErrors
import kotlinx.coroutines.runBlocking
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowEnvironment
import java.io.File
import java.nio.file.Files
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertTrue

/** An update moved the app to "All files access": projects in shared storage wait for the user's permission. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w411dp-h891dp-xxhdpi")
class StorageAccessBannerTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    @Test
    fun `Home says that projects need access and opens the switch that brings them back`() {
        ShadowEnvironment.addExternalDir("shared")
        val application = ApplicationProvider.getApplicationContext<Application>()
        val access = shadowOf(application.getSystemService(AppOpsManager::class.java))
        fun setAccess(mode: Int) = access.setMode("android:manage_external_storage", Process.myUid(), application.packageName, mode)
        setAccess(AppOpsManager.MODE_ERRORED)
        val folder = Files.createTempDirectory("nf-shared").resolve("game").toFile().apply { mkdirs() }
        File(folder, "main.c").writeText("int main(void) { return 0; }\n")
        val opened = runBlocking { (application as NativeForgeApplication).container.projectRepository.openFolder(folder) }
        assertNotNull(opened.getOrNull(), opened.errorOrNull()?.message)
        val away = File(folder.parentFile, "away")
        assertTrue(folder.renameTo(away))

        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            compose.waitUntil(timeoutMillis = 30_000) {
                compose.onAllNodesWithText("1 project is in a folder", substring = true).fetchSemanticsNodes().isNotEmpty()
            }
            compose.onNodeWithText("Allow access").performClick()
            compose.waitForIdle()
            assertEquals(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, shadowOf(application).nextStartedActivity?.action)

            // The user turns the switch on and comes back.
            scenario.moveToState(Lifecycle.State.CREATED)
            assertTrue(away.renameTo(folder))
            setAccess(AppOpsManager.MODE_ALLOWED)
            scenario.moveToState(Lifecycle.State.RESUMED)
            compose.waitUntil(timeoutMillis = 30_000) { compose.onAllNodesWithText("game").fetchSemanticsNodes().isNotEmpty() }
            assertEquals(0, compose.onAllNodesWithText("1 project is in a folder", substring = true).fetchSemanticsNodes().size)
        }
    }
}
