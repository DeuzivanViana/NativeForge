package io.nativeforge.app.ui.workspace

import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.vcs.GitClient
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.nio.file.Files
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

/** Runs against real repositories in temporary folders (JGit needs no git binary). */
@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceGitTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private val client = GitClient(Files.createTempDirectory("nf-git-home").toFile())

    private fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceGit> {
        val host = FakeWorkspaceHost.inTest(this)
        val git = WorkspaceGit(host, git = { client }, identity = { WorkspaceGit.identityOf("Test", "test@example.invalid") })
        return host to git
    }

    @Test
    fun `a folder without a repository has no status`() = runTest {
        val (host, git) = setUp()
        git.refresh()
        advanceUntilIdle()
        assertNull(host.state.value.git)
    }

    @Test
    fun `initializing creates a repository and refreshes the explorer`() = runTest {
        val (host, git) = setUp()
        host.write("src/main.c", "int main(void) { return 0; }")
        git.init()
        advanceUntilIdle()

        assertTrue(client.isRepository(host.root))
        assertNull(host.state.value.gitBusy)
        assertEquals(1, host.messages.size)
        assertEquals(1, host.fileRefreshes)

        git.refresh()
        advanceUntilIdle()
        assertTrue("src/main.c" in assertNotNull(host.state.value.git).changes)
    }

    @Test
    fun `commit saves unsaved files first`() = runTest {
        val (host, git) = setUp()
        client.init(host.root)
        val file = host.write("src/main.c", "old", dirty = true)
        host.type(file, "new")
        git.commit("First")
        advanceUntilIdle()

        assertEquals(1, host.saveAlls)
        assertEquals("new", file.readText())
        assertEquals("First", client.log(host.root).single().message.trim())
        assertEquals("Test", client.log(host.root).single().author)
    }

    @Test
    fun `discard restores the file, closes the diff and re-reads open files`() = runTest {
        val (host, git) = setUp()
        client.init(host.root)
        val file = host.write("src/main.c", "committed")
        git.commit("First")
        advanceUntilIdle()
        file.writeText("changed")

        git.showDiff("src/main.c")
        advanceUntilIdle()
        assertTrue(assertNotNull(host.state.value.diff).text.contains("changed"))

        git.discard("src/main.c")
        advanceUntilIdle()
        assertEquals("committed", file.readText())
        assertNull(host.state.value.diff)
        assertEquals(1, host.reloads)
    }

    @Test
    fun `a failed operation shows the error and re-reads nothing`() = runTest {
        val (host, git) = setUp()
        client.init(host.root)
        git.pull(credentials = null)
        advanceUntilIdle()

        assertEquals(0, host.reloads)
        assertNull(host.state.value.gitBusy)
        assertTrue(host.messages.single().isNotBlank())
    }

    @Test
    fun `one operation at a time`() = runTest {
        val (host, git) = setUp()
        host.state.value = host.state.value.copy(gitBusy = "Pulling…")
        git.init()
        advanceUntilIdle()
        assertTrue(host.messages.isEmpty())
        assertTrue(!client.isRepository(host.root))
    }

    @Test
    fun `a second tap while files are being saved does not start a second operation`() = runTest {
        val (host, git) = setUp()
        git.init()
        git.init()
        advanceUntilIdle()
        assertEquals(1, host.messages.size)
        assertNull(host.state.value.gitBusy)
    }

    @Test
    fun `commits without a name in Settings get a placeholder author`() {
        val identity = WorkspaceGit.identityOf(" ", "")
        assertEquals("NativeForge user", identity.name)
        assertEquals("user@nativeforge.invalid", identity.email)
    }
}
