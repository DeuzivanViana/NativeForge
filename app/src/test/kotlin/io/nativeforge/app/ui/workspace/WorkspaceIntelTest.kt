package io.nativeforge.app.ui.workspace

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.intel.IntelStatus
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.feature.editor.EditorDocument
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** No clangd or clang-format is installed here: these cover the paths that need neither. */
@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceIntelTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private val settings = MutableStateFlow(AppSettings())

    private fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceIntel> {
        val host = FakeWorkspaceHost.inTest(this)
        val container = ApplicationProvider.getApplicationContext<NativeForgeApplication>().container
        return host to WorkspaceIntel(host, settings, container.toolchain, container.buildProject, container.packageManager)
    }

    @Test
    fun `formatting a file that is not C or C++ explains why`() = runTest {
        val (host, intel) = setUp()
        val file = host.write("notes.txt", "hello", open = true)
        host.editor.open(host.documents.getValue(file.path))

        intel.formatDocument()
        advanceUntilIdle()
        assertEquals(1, host.messages.size)

        assertFalse(intel.formatInPlace(host.editor, EditorDocument(file.path, "hello"), quiet = true))
        assertEquals(1, host.messages.size)
    }

    @Test
    fun `a read-only project is neither formatted nor renamed`() = runTest {
        val (host, intel) = setUp()
        host.setReadOnly(true)
        val file = host.write("src/main.c", "int  main(void){return 0;}", open = true)
        host.editor.open(host.documents.getValue(file.path))

        intel.formatDocument()
        intel.renameSymbol("start")
        advanceUntilIdle()

        assertEquals(2, host.messages.size)
        assertTrue(host.messages.all { "read-only" in it }, host.messages.toString())
        assertFalse(intel.formatInPlace(host.editor, host.documents.getValue(file.path), quiet = true))
        assertEquals("int  main(void){return 0;}", file.readText())
    }

    @Test
    fun `with code intelligence off clangd is not started`() = runTest {
        val (host, intel) = setUp()
        settings.value = AppSettings(codeIntelligence = false)
        intel.start()
        advanceUntilIdle()
        assertEquals(IntelStatus.Off, host.intel.status.value)
    }

    @Test
    fun `with code intelligence on, a missing clangd is reported`() = runTest {
        val (host, intel) = setUp()
        intel.start()
        advanceUntilIdle()
        assertIs<IntelStatus.Unavailable>(host.intel.status.value)
    }

    @Test
    fun `the first settings seen are only remembered`() = runTest {
        val (host, intel) = setUp()
        intel.applySettings(enabled = true, clangTidy = false)
        assertEquals(IntelStatus.Off, host.intel.status.value)

        intel.applySettings(enabled = true, clangTidy = false)
        assertEquals(IntelStatus.Off, host.intel.status.value)

        // A real change restarts clangd (here: finds it missing).
        intel.applySettings(enabled = true, clangTidy = true)
        advanceUntilIdle()
        assertIs<IntelStatus.Unavailable>(host.intel.status.value)
    }

    @Test
    fun `reanalyzing with code intelligence off explains why`() = runTest {
        val (host, intel) = setUp()
        settings.value = AppSettings(codeIntelligence = false)
        intel.reanalyze()
        advanceUntilIdle()
        assertEquals(1, host.messages.size)
        assertEquals(IntelStatus.Off, host.intel.status.value)
    }

    @Test
    fun `reanalyzing restarts clangd and reports a missing one`() = runTest {
        val (host, intel) = setUp()
        intel.reanalyze()
        advanceUntilIdle()
        assertIs<IntelStatus.Unavailable>(host.intel.status.value)
        assertEquals(1, host.messages.size)
    }

    @Test
    fun `a change during a build restarts clangd only when the build is over`() = runTest {
        val (host, intel) = setUp()
        intel.start()
        advanceUntilIdle()
        assertIs<IntelStatus.Unavailable>(host.intel.status.value)

        // Turned off without telling WorkspaceIntel: a restart would now stop clangd (Off),
        // which shows whether and when it happened.
        settings.value = AppSettings(codeIntelligence = false)
        host.state.update {
            it.copy(
                buildStatus = BuildStatus.RUNNING,
                project = it.project!!.copy(config = it.project!!.config.copy(compilerFlags = listOf("-DNEW_LIBRARY"))),
            )
        }
        intel.refresh()
        advanceUntilIdle()
        assertIs<IntelStatus.Unavailable>(host.intel.status.value)

        host.state.update { it.copy(buildStatus = BuildStatus.SUCCEEDED) }
        intel.buildFinished()
        advanceUntilIdle()
        assertEquals(IntelStatus.Off, host.intel.status.value)
    }

    @Test
    fun `a build without changes does not restart clangd`() = runTest {
        val (host, intel) = setUp()
        intel.start()
        advanceUntilIdle()
        settings.value = AppSettings(codeIntelligence = false)
        intel.buildFinished()
        advanceUntilIdle()
        assertIs<IntelStatus.Unavailable>(host.intel.status.value)
    }

    @Test
    fun `hover text is dismissed`() = runTest {
        val (host, intel) = setUp()
        host.state.value = host.state.value.copy(hoverText = "int x")
        intel.dismissHover()
        assertNull(host.state.value.hoverText)
    }

    @Test
    fun `live counts are zero without diagnostics`() = runTest {
        val (host, intel) = setUp()
        host.state.value = host.state.value.copy(liveErrors = 3, liveWarnings = 2)
        intel.refreshLiveCounts()
        assertEquals(0, host.state.value.liveErrors)
        assertTrue(host.state.value.liveWarnings == 0)
    }

    @Test
    fun `find references in a file that is not C or C++ explains why`() = runTest {
        val (host, intel) = setUp()
        val file = host.write("notes.txt", "hello", open = true)
        host.editor.open(host.documents.getValue(file.path))

        intel.findReferences()
        advanceUntilIdle()
        assertEquals(1, host.messages.size)
        assertNull(host.state.value.references)
    }

    @Test
    fun `find references without clangd explains why`() = runTest {
        val (host, intel) = setUp()
        val file = host.write("main.c", "int x;", open = true)
        host.editor.open(host.documents.getValue(file.path))

        intel.findReferences()
        advanceUntilIdle()
        assertEquals(1, host.messages.size)
        assertNull(host.state.value.references)
    }

    @Test
    fun `the references list is dismissed`() = runTest {
        val (host, intel) = setUp()
        val list = io.nativeforge.core.codeintel.ReferenceList(emptyList(), 0, 0)
        host.state.value = host.state.value.copy(references = ReferencesView("score", list))
        intel.dismissReferences()
        assertNull(host.state.value.references)
    }

    @Test
    fun `parameter hints asked for by hand without clangd explain why`() = runTest {
        val (host, intel) = setUp()
        val file = host.write("main.c", "int main(void) { printf(", open = true)
        host.editor.open(host.documents.getValue(file.path))

        intel.showParameterHints()
        advanceUntilIdle()
        assertEquals(1, host.messages.size)
        assertNull(intel.signatureHelp.value)
    }

    @Test
    fun `typing into a call without clangd shows no hints and no message`() = runTest {
        val (host, intel) = setUp()
        val file = host.write("main.c", "int main(void) { printf(", open = true)
        host.editor.open(host.documents.getValue(file.path))

        intel.signatureHelpTrigger(host.editor, opened = true)
        intel.signatureHelpTrigger(host.editor, opened = false)
        advanceUntilIdle()
        assertTrue(host.messages.isEmpty())
        assertNull(intel.signatureHelp.value)
    }

    @Test
    fun `with parameter hints off typing a call asks nothing`() = runTest {
        val (host, intel) = setUp()
        settings.value = AppSettings(parameterHints = false)
        intel.signatureHelpTrigger(host.editor, opened = true)
        advanceUntilIdle()
        assertTrue(host.messages.isEmpty())
        assertNull(intel.signatureHelp.value)
        intel.dismissParameterHints()
        assertNull(intel.signatureHelp.value)
    }
}
