package io.nativeforge.app.ui.workspace

import io.nativeforge.app.settings.AppSettings
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.vcs.GitStatus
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
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceIndentationTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceIndentation> {
        val host = FakeWorkspaceHost.inTest(this)
        val defaults = AppSettings()
        val settings = MutableStateFlow(defaults.copy(editor = defaults.editor.copy(tabWidth = 2)))
        return host to WorkspaceIndentation(host, settings)
    }

    @Test
    fun `converting the project rewrites its sources and nothing else`() = runTest {
        val (host, indentation) = setUp()
        host.state.value = host.state.value.copy(git = GitStatus(branch = "main", changes = emptyMap()))
        val source = host.write("src/a.c", FOUR)
        val background = host.write("src/b.c", FOUR, open = true)
        val unsaved = host.write("src/c.c", "", dirty = true)
        host.type(unsaved, FOUR)
        val make = host.write("Makefile", "all:\n\tcc a.c\n")
        val notes = host.write("notes.md", FOUR)
        val built = host.write("build/gen.c", FOUR)

        indentation.convertProject()
        advanceUntilIdle()

        assertEquals(TWO, source.readText())
        assertEquals(TWO, background.readText())
        // Reopening the tab reads the new text.
        assertFalse(background.path in host.documents)
        assertEquals("", unsaved.readText())
        assertEquals(TWO, host.documents.getValue(unsaved.path).text())
        assertTrue(unsaved.path in host.state.value.dirtyFiles)
        assertEquals("all:\n\tcc a.c\n", make.readText())
        assertEquals(FOUR, notes.readText())
        assertEquals(FOUR, built.readText())
        assertEquals("Indentation set to 2 spaces in 3 files", host.messages.single())
        assertEquals(1, host.gitRefreshes)

        indentation.convertProject()
        advanceUntilIdle()
        assertEquals("The project already uses 2 spaces", host.messages.last())
    }

    @Test
    fun `the project's own tab width wins over the one from Settings`() = runTest {
        val (host, indentation) = setUp()
        host.state.value = host.state.value.let { it.copy(project = it.project!!.let { p -> p.copy(config = p.config.copy(tabWidth = 4)) }) }
        val source = host.write("src/a.c", TWO)
        indentation.convertProject()
        advanceUntilIdle()
        assertEquals(FOUR, source.readText())
    }

    @Test
    fun `a file that is not UTF-8 is left alone and reported`() = runTest {
        val (host, indentation) = setUp()
        val bytes = "// caf\u00e9\n$FOUR".toByteArray(Charsets.ISO_8859_1)
        val file = host.write("src/old.c", "").apply { writeBytes(bytes) }
        indentation.convertProject()
        advanceUntilIdle()
        assertTrue(bytes.contentEquals(file.readBytes()))
        assertTrue("1" in host.messages.single(), host.messages.single())
    }

    @Test
    fun `a read-only project is not converted`() = runTest {
        val (host, indentation) = setUp()
        val source = host.write("src/a.c", FOUR)
        host.setReadOnly(true)
        indentation.convertProject()
        indentation.convertFile()
        advanceUntilIdle()
        assertEquals(FOUR, source.readText())
        assertTrue(host.messages.size == 2 && host.messages.all { "read-only" in it })
    }

    private companion object {
        const val FOUR = "int main(void) {\n    if (1) {\n        return 0;\n    }\n}\n"
        const val TWO = "int main(void) {\n  if (1) {\n    return 0;\n  }\n}\n"
    }
}
