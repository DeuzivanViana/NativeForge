package io.nativeforge.app.ui.workspace

import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.app.git.GitCredentialStore
import io.nativeforge.core.vcs.FileChange
import io.nativeforge.core.vcs.GitClient
import io.nativeforge.core.vcs.GitCredentials
import io.nativeforge.core.vcs.log
import io.nativeforge.core.vcs.setRemote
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

    private val credentials = GitCredentialStore(prefs = null, cipher = null)

    private fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceGit> {
        val host = FakeWorkspaceHost.inTest(this)
        val git = WorkspaceGit(host, git = { client }, identity = { WorkspaceGit.identityOf("Test", "test@example.invalid") }, credentials = credentials)
        return host to git
    }

    /** A repository with one commit of src/main.c. */
    private fun TestScope.committed(): Pair<FakeWorkspaceHost, WorkspaceGit> {
        val (host, git) = setUp()
        client.init(host.root)
        host.write("src/main.c", "int main(void) { return 0; }")
        git.commit("First")
        advanceUntilIdle()
        host.messages.clear()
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
        git.pull()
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
    fun `staging is quiet and the commit takes only what is staged`() = runTest {
        val (host, git) = committed()
        host.write("src/main.c", "int main(void) { return 1; }")
        host.write("src/util.c", "void util(void) {}")
        git.stage(listOf("src/util.c"))
        advanceUntilIdle()
        git.refresh()
        advanceUntilIdle()

        val status = assertNotNull(host.state.value.git)
        assertEquals(mapOf("src/util.c" to FileChange.ADDED), status.staged)
        assertTrue(host.messages.isEmpty(), "no message for staging")

        git.commit("Util")
        advanceUntilIdle()
        git.refresh()
        advanceUntilIdle()
        assertEquals(setOf("src/main.c"), assertNotNull(host.state.value.git).changes.keys)
    }

    @Test
    fun `undo last commit puts its message back in the commit box`() = runTest {
        val (host, git) = committed()
        host.write("README.md", "x")
        git.commit("Second")
        advanceUntilIdle()
        git.undoLastCommit()
        advanceUntilIdle()
        assertEquals("Second", host.state.value.gitCommitDraft)
        git.commitDraftShown()
        assertNull(host.state.value.gitCommitDraft)
        assertEquals(listOf("First"), client.log(host.root).map { it.message })
    }

    @Test
    fun `the branches dialog is read again after an operation`() = runTest {
        val (host, git) = committed()
        git.openBranches()
        advanceUntilIdle()
        assertEquals(listOf("main"), (host.state.value.gitSheet as GitSheet.Branches).branches.map { it.name })

        git.createBranch("feature", startPoint = null, checkout = true)
        advanceUntilIdle()
        val branches = (host.state.value.gitSheet as GitSheet.Branches).branches
        assertEquals(listOf("feature", "main"), branches.map { it.name })
        assertTrue(branches.single { it.name == "feature" }.isCurrent)
        assertEquals(1, host.reloads, "switching re-reads open files")

        git.closeSheet()
        git.deleteBranch("main", force = false)
        advanceUntilIdle()
        assertNull(host.state.value.gitSheet, "a closed dialog stays closed")
    }

    @Test
    fun `history opens a commit, then a file, and goes back`() = runTest {
        val (host, git) = committed()
        git.openHistory()
        advanceUntilIdle()
        val commit = (host.state.value.gitSheet as GitSheet.History).commits.single()
        git.showCommit(commit.id)
        advanceUntilIdle()
        val details = assertNotNull((host.state.value.gitSheet as GitSheet.History).details)
        assertTrue(details.files.any { it.path == "src/main.c" })
        git.showCommitFile("src/main.c")
        advanceUntilIdle()
        assertTrue(assertNotNull((host.state.value.gitSheet as GitSheet.History).diff).text.contains("+int main"))
        git.historyBack()
        assertNull((host.state.value.gitSheet as GitSheet.History).diff)
        git.historyBack()
        assertNull((host.state.value.gitSheet as GitSheet.History).details)
    }

    @Test
    fun `a file or folder goes to the gitignore once`() = runTest {
        val (host, git) = committed()
        git.ignore("out", isDirectory = true)
        advanceUntilIdle()
        git.ignore("out", isDirectory = true)
        advanceUntilIdle()
        assertEquals("build/\n/out/\n", java.io.File(host.root, ".gitignore").readText())
        assertEquals(2, host.messages.size)
    }

    @Test
    fun `signing in keeps the credentials for the remote's host`() = runTest {
        val (host, git) = committed()
        git.requestSignIn()
        advanceUntilIdle()
        assertNull(host.state.value.gitSignIn, "no remote, no sign-in")
        assertTrue(host.messages.single().isNotBlank())

        client.setRemote(host.root, "origin", "https://git.example.com/me/demo.git")
        git.requestSignIn()
        advanceUntilIdle()
        assertEquals("git.example.com", assertNotNull(host.state.value.gitSignIn).host)
        git.signIn(" me ", "token ", remember = false)
        assertNull(host.state.value.gitSignIn)
        assertEquals(GitCredentials("me", "token"), credentials.get("git.example.com"))

        git.requestSignIn()
        advanceUntilIdle()
        assertEquals("me", assertNotNull(host.state.value.gitSignIn).username)
        git.forgetSignIn()
        assertNull(credentials.get("git.example.com"))
    }

    @Test
    fun `commits without a name in Settings get a placeholder author`() {
        val identity = WorkspaceGit.identityOf(" ", "")
        assertEquals("NativeForge user", identity.name)
        assertEquals("user@nativeforge.invalid", identity.email)
    }
}
