package io.nativeforge.app.ui.workspace

import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.project.model.ProjectConfig
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.runTest
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class WorkspaceFilesTest {

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private fun TestScope.setUp(): Pair<FakeWorkspaceHost, WorkspaceFiles> {
        val host = FakeWorkspaceHost.inTest(this)
        return host to WorkspaceFiles(host)
    }

    @Test
    fun `a new file is created, listed and opened`() = runTest {
        val (host, files) = setUp()
        files.createFile("src/util.c")
        advanceUntilIdle()

        val file = File(host.root, "src/util.c")
        assertTrue(file.isFile)
        assertEquals(listOf(file), host.opened)
        assertTrue(host.state.value.files.any { it.relativePath == "src/util.c" })
        assertEquals(1, host.gitRefreshes)
    }

    @Test
    fun `an existing file is opened, not emptied`() = runTest {
        val (host, files) = setUp()
        val file = host.write("src/main.c", "int main(void) { return 0; }")
        files.createFile("src/main.c")
        advanceUntilIdle()
        assertEquals("int main(void) { return 0; }", file.readText())
        assertEquals(listOf(file), host.opened)
    }

    @Test
    fun `names outside the project or in git are refused`() = runTest {
        val (host, files) = setUp()
        files.createFile("../escape.c")
        files.createFolder(".git/hooks")
        advanceUntilIdle()
        assertEquals(2, host.messages.size)
        assertFalse(File(host.root.parentFile, "escape.c").exists())
        assertTrue(host.opened.isEmpty())
    }

    @Test
    fun `a read-only project refuses new, renamed and deleted files`() = runTest {
        val (host, files) = setUp()
        host.setReadOnly(true)
        val file = host.write("src/main.c", "int main(void) { return 0; }")
        files.createFile("src/new.c")
        files.createFolder("src/more")
        files.rename(file, "other.c")
        files.delete(file)
        advanceUntilIdle()

        assertEquals(4, host.messages.size)
        assertTrue(host.messages.all { "read-only" in it }, host.messages.toString())
        assertTrue(file.isFile)
        assertFalse(File(host.root, "src/new.c").exists())
        assertFalse(File(host.root, "src/more").exists())
        assertFalse(File(host.root, "src/other.c").exists())
        assertTrue(host.moved.isEmpty() && host.deleted.isEmpty() && host.opened.isEmpty())
    }

    @Test
    fun `a new folder opens with its parents in the explorer`() = runTest {
        val (host, files) = setUp()
        files.createFolder("src/game/levels")
        advanceUntilIdle()
        assertTrue(File(host.root, "src/game/levels").isDirectory)
        assertTrue(host.state.value.expandedDirs.containsAll(listOf("src", "src/game", "src/game/levels")))
    }

    @Test
    fun `renaming saves open files first and tells the tabs`() = runTest {
        val (host, files) = setUp()
        val file = host.write("src/a.c", "old", dirty = true)
        host.type(file, "typed")
        files.rename(file, " b.c ")
        advanceUntilIdle()

        val target = File(host.root, "src/b.c")
        assertEquals("typed", target.readText())
        assertFalse(file.exists())
        assertEquals(listOf(file.path to target.path), host.moved)
    }

    @Test
    fun `renaming onto an existing file or to a path fails`() = runTest {
        val (host, files) = setUp()
        val a = host.write("src/a.c", "a")
        host.write("src/b.c", "b")
        files.rename(a, "b.c")
        files.rename(a, "../c.c")
        files.rename(a, "..")
        advanceUntilIdle()
        assertEquals("a", a.readText())
        assertEquals(3, host.messages.size)
        assertTrue(host.moved.isEmpty())
    }

    @Test
    fun `deleting a folder removes it and closes its tabs`() = runTest {
        val (host, files) = setUp()
        host.write("src/game/player.c", "")
        val folder = File(host.root, "src/game")
        files.delete(folder)
        advanceUntilIdle()
        assertFalse(folder.exists())
        assertEquals(listOf(folder.path), host.deleted)
    }

    @Test
    fun `the project file and the root cannot be deleted`() = runTest {
        val (host, files) = setUp()
        val config = host.write(ProjectConfig.FILE_NAME, "{}")
        files.delete(config)
        files.delete(host.root)
        advanceUntilIdle()
        assertTrue(config.exists())
        assertEquals(2, host.messages.size)
        assertTrue(host.deleted.isEmpty())
    }

    @Test
    fun `folders are read when they open`() = runTest {
        val (host, files) = setUp()
        host.write("vendor/lib/x.c", "")
        files.refresh()
        advanceUntilIdle()
        assertFalse(host.state.value.files.any { it.relativePath == "vendor/lib" })

        files.toggleDirectory("vendor")
        advanceUntilIdle()
        assertTrue(host.state.value.files.any { it.relativePath == "vendor/lib" })

        files.toggleDirectory("vendor")
        assertFalse("vendor" in host.state.value.expandedDirs)
        files.collapseAll()
        assertTrue(host.state.value.expandedDirs.isEmpty())
    }

    @Test
    fun `go to file lists every file, in closed folders too`() = runTest {
        val (host, files) = setUp()
        host.write("vendor/lib/x.c", "")
        host.write("src/main.c", "")
        val all = files.allFiles().map { it.relativePath }
        assertEquals(setOf("vendor/lib/x.c", "src/main.c"), all.toSet())
    }
}
