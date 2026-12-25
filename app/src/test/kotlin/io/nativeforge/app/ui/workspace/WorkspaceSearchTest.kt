package io.nativeforge.app.ui.workspace

import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.project.search.SearchQuery
import kotlinx.coroutines.ExperimentalCoroutinesApi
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
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceSearchTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceSearch> {
        val host = FakeWorkspaceHost.inTest(this)
        return host to WorkspaceSearch(host)
    }

    @Test
    fun `search covers files on disk and unsaved editor text`() = runTest {
        val (host, search) = setUp()
        host.write("src/a.c", "int score = 0;")
        val b = host.write("src/b.c", "nothing here", dirty = true)
        host.type(b, "score++;")

        search.search(SearchQuery("score"))
        advanceUntilIdle()

        val state = search.state.value
        assertFalse(state.running)
        assertEquals(setOf("src/a.c", "src/b.c"), state.result.files.map { it.relativePath }.toSet())
    }

    @Test
    fun `typing quickly runs only the last search`() = runTest {
        val (host, search) = setUp()
        host.write("src/a.c", "alpha beta")
        search.search(SearchQuery("alp"))
        search.search(SearchQuery("beta"))
        advanceUntilIdle()
        assertEquals("beta", search.state.value.query.text)
        assertEquals(1, search.state.value.result.files.size)
    }

    @Test
    fun `an invalid regular expression is reported, not searched`() = runTest {
        val (_, search) = setUp()
        search.search(SearchQuery("(", regex = true))
        advanceUntilIdle()
        assertNotNull(search.state.value.error)
        assertTrue(search.state.value.result.files.isEmpty())

        search.search(SearchQuery(""))
        assertNull(search.state.value.error)
    }

    @Test
    fun `replace keeps the encoding of a Latin-1 file`() = runTest {
        val (host, search) = setUp()
        val file = host.write("src/a.c", "")
        host.documents.remove(file.path)
        file.writeBytes("int score; // ação".toByteArray(Charsets.ISO_8859_1))
        search.search(SearchQuery("score"))
        advanceUntilIdle()

        search.setReplacement("points")
        search.replaceAll()
        advanceUntilIdle()

        assertEquals("int points; // ação", file.readText(Charsets.ISO_8859_1))
    }

    @Test
    fun `replace rewrites closed files and edits unsaved ones in memory`() = runTest {
        val (host, search) = setUp()
        host.state.value = host.state.value.copy(git = io.nativeforge.core.vcs.GitStatus(branch = "main", changes = emptyMap()))
        val onDisk = host.write("src/a.c", "int score = score + 1;")
        val unsaved = host.write("src/b.c", "", dirty = true)
        host.type(unsaved, "score--;")
        search.search(SearchQuery("score"))
        advanceUntilIdle()

        search.setReplacement("points")
        search.replaceAll()
        advanceUntilIdle()

        assertEquals("int points = points + 1;", onDisk.readText())
        assertEquals("", unsaved.readText())
        assertEquals("points--;", host.documents.getValue(unsaved.path).text())
        assertTrue(unsaved.path in host.state.value.dirtyFiles)
        assertEquals(1, host.messages.size)
        assertEquals(1, host.gitRefreshes)
        // The search runs again: nothing left to find.
        assertTrue(search.state.value.result.files.isEmpty())
    }

    @Test
    fun `a read-only project is searched but not replaced in`() = runTest {
        val (host, search) = setUp()
        val onDisk = host.write("src/a.c", "int score = 0;")
        search.search(SearchQuery("score"))
        advanceUntilIdle()
        host.setReadOnly(true)

        search.setReplacement("points")
        search.replaceAll()
        advanceUntilIdle()

        assertEquals("int score = 0;", onDisk.readText())
        assertEquals(1, host.messages.size)
        assertTrue("read-only" in host.messages.single())
        assertEquals(1, search.state.value.result.files.size)
    }

    @Test
    fun `opening a match in a closed file opens it`() = runTest {
        val (host, search) = setUp()
        val file = host.write("src/a.c", "int score;")
        search.search(SearchQuery("score"))
        advanceUntilIdle()
        val match = search.state.value.result.files.single().matches.single()

        search.openMatch(file, match)
        advanceUntilIdle()
        assertEquals(listOf(file), host.opened)
        // The match is selected once the file is shown, not after a guessed delay.
        assertEquals(file.path, host.editor.document?.path)
    }
}
