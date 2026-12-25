package io.nativeforge.app.ui.workspace

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import java.nio.file.Files
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceConfigTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private val workspace = Files.createTempDirectory("nf-projects").toFile()

    private suspend fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceConfig> {
        val project = (FileSystemProjectRepository(workspace).create("Demo", ProjectTemplates.all.first()) as Outcome.Success).value
        val host = FakeWorkspaceHost.inTest(this, project.root)
        // On the test's scheduler, so advanceUntilIdle() waits for its file I/O.
        val repository = FileSystemProjectRepository(workspace, dispatchers = object : DispatcherProvider {
            override val io = host.io
            override val default = host.io
        })
        host.state.value = host.state.value.copy(project = project)
        val container = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container
        val intel = WorkspaceIntel(host, MutableStateFlow(AppSettings(codeIntelligence = false)), container.toolchain, container.buildProject, container.packageManager)
        return host to WorkspaceConfig(host, repository, intel)
    }

    private fun FakeWorkspaceHost.configFile() = File(root, ProjectConfig.FILE_NAME)

    @Test
    fun `reload publishes edits made outside the app`() = runTest {
        val (host, config) = setUp()
        val file = host.configFile()
        file.writeText(file.readText().replace("\"Demo\"", "\"Renamed\""))

        assertIs<Outcome.Success<*>>(config.reload())
        assertEquals("Renamed", host.state.value.project?.config?.name)
    }

    @Test
    fun `read-only mode saves pending edits first, then is written and published`() = runTest {
        val (host, config) = setUp()
        val source = host.write("src/extra.c", "int a;", dirty = true)
        host.type(source, "int b;")

        config.setReadOnly(true)
        advanceUntilIdle()
        assertEquals("int b;", source.readText())
        assertTrue(host.state.value.project!!.config.readOnly)
        assertTrue("\"readOnly\": true" in host.configFile().readText())

        config.setReadOnly(false)
        advanceUntilIdle()
        assertFalse(host.state.value.project!!.config.readOnly)
        assertTrue("\"readOnly\": false" in host.configFile().readText())
        assertEquals(2, host.messages.size)
    }

    @Test
    fun `the tab width is written and in place before what follows, and null goes back to Settings`() = runTest {
        val (host, config) = setUp()
        val widths = mutableListOf<Int>()
        config.setTabWidth(8) { widths += host.state.value.tabWidth(2) }
        advanceUntilIdle()
        assertTrue("\"tabWidth\": 8" in host.configFile().readText())

        config.setTabWidth(null) { widths += host.state.value.tabWidth(2) }
        advanceUntilIdle()
        assertEquals(listOf(8, 2), widths)
        assertNull(host.state.value.project!!.config.tabWidth)
    }

    @Test
    fun `an invalid file keeps the last values and says why`() = runTest {
        val (host, config) = setUp()
        host.configFile().writeText("{ not json")

        assertNull(config.fresh())
        assertEquals("Demo", host.state.value.project?.config?.name)
        assertEquals(1, host.messages.size)
    }

    @Test
    fun `build settings are applied on top of the file as it is now`() = runTest {
        val (host, config) = setUp()
        val file = host.configFile()
        file.writeText(file.readText().replace("\"Demo\"", "\"Edited by hand\""))

        config.update { it.copy(compilerFlags = listOf("-O2")) }
        advanceUntilIdle()

        val saved = host.state.value.project!!.config
        assertEquals(listOf("-O2"), saved.compilerFlags)
        assertEquals("Edited by hand", saved.name)
        assertTrue(file.readText().contains("-O2"))
        assertEquals(1, host.messages.size)
    }

    @Test
    fun `dialogs open after the file was read again`() = runTest {
        val (host, config) = setUp()
        val file = host.configFile()
        file.writeText(file.readText().replace("\"Demo\"", "\"Fresh\""))
        var shownWith: String? = null
        config.refreshThen { shownWith = host.state.value.project?.config?.name }
        advanceUntilIdle()
        assertEquals("Fresh", shownWith)
    }

    @Test
    fun `only the project's own nativeforge json is the config file`() = runTest {
        val (host, config) = setUp()
        assertTrue(config.isConfigFile(host.configFile().path))
        assertFalse(config.isConfigFile(File(host.root, "sub/${ProjectConfig.FILE_NAME}").path))
    }
}
