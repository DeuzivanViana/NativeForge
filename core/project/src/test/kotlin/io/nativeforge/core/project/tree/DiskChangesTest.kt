package io.nativeforge.core.project.tree

import org.junit.Rule
import org.junit.rules.TemporaryFolder
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class DiskChangesTest {

    @get:Rule
    val temp = TemporaryFolder()

    @Test
    fun `a file written by another program is reported once`() {
        val file = temp.newFile("main.c").apply { writeText("int main(void) { return 0; }\n") }
        val changes = DiskChanges()
        changes.remember(file.path)
        assertEquals(DiskChanges.Result(), changes.check(dirty = emptySet()))

        file.writeText("int main(void) { return 1; } // edited in the terminal\n")
        file.setLastModified(file.lastModified() + 2_000)
        assertEquals(DiskChanges.Result(reload = listOf(file.path)), changes.check(dirty = emptySet()))
        // The caller reloads it and remembers the new version; nothing more until it changes again.
        changes.remember(file.path)
        assertEquals(DiskChanges.Result(), changes.check(dirty = emptySet()))
    }

    @Test
    fun `unsaved edits are not replaced, and the conflict is reported only once`() {
        val file = temp.newFile("a.h").apply { writeText("#pragma once\n") }
        val changes = DiskChanges()
        changes.remember(file.path)
        file.writeText("#pragma once\nint x;\n")
        file.setLastModified(file.lastModified() + 2_000)

        assertEquals(DiskChanges.Result(conflicts = listOf(file.path)), changes.check(dirty = setOf(file.path)))
        assertEquals(DiskChanges.Result(), changes.check(dirty = setOf(file.path)))
    }

    @Test
    fun `deleted files and files never remembered are left alone`() {
        val gone = temp.newFile("gone.c").apply { writeText("x") }
        val changes = DiskChanges()
        changes.remember(gone.path)
        gone.delete()
        assertEquals(DiskChanges.Result(), changes.check(dirty = emptySet()))
        assertNull(FileStamp.of(gone))
    }

    @Test
    fun `moves and closes follow the editor's tabs`() {
        val dir = temp.newFolder("src")
        val file = java.io.File(dir, "a.c").apply { writeText("a") }
        val changes = DiskChanges()
        changes.remember(file.path)
        val moved = java.io.File(temp.root, "lib/a.c").apply { parentFile.mkdirs() }
        file.renameTo(moved)
        changes.moved(dir.path, java.io.File(temp.root, "lib").path)
        assertTrue(changes.check(emptySet()).reload.isEmpty())
        moved.writeText("changed")
        moved.setLastModified(moved.lastModified() + 2_000)
        assertEquals(listOf(moved.path), changes.check(emptySet()).reload)

        changes.forget(moved.path)
        moved.writeText("changed again, longer")
        assertEquals(DiskChanges.Result(), changes.check(emptySet()))
    }
}
