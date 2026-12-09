package io.nativeforge.core.project.tree

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull
import io.nativeforge.core.common.SafeFiles
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ProjectWatcherTest {

    private val root: File = Files.createTempDirectory("nf-watch").toFile().apply {
        File(this, "src").mkdirs()
        File(this, "build").mkdirs()
    }

    @Test
    fun `a new file in a source folder is reported`() = runBlocking {
        val change = async { withTimeout(10_000) { ProjectWatcher(root).changes(quietMillis = 50).first() } }
        delay(300) // let the watcher register its folders
        File(root, "src/new.c").writeText("")
        change.await()
    }

    @Test
    fun `files in folders created after the start are reported too`() = runBlocking {
        val change = async { withTimeout(10_000) { ProjectWatcher(root).changes(quietMillis = 50).first() } }
        delay(300)
        File(root, "src/game").mkdirs()
        change.await()
    }

    @Test
    fun `a file replaced by an atomic save is not reported`() = runBlocking {
        val file = File(root, "src/main.c").apply { writeText("int main(void) { return 0; }") }
        val change = async { withTimeoutOrNull(1_500) { ProjectWatcher(root).changes(quietMillis = 50).first() } }
        delay(300)
        // An auto save: a temporary file renamed over the existing one.
        SafeFiles.writeTextAtomically(file, "int main(void) { return 1; }")
        assertNull(change.await())
    }

    @Test
    fun `a deleted file is reported`() = runBlocking {
        val file = File(root, "src/old.c").apply { writeText("") }
        val change = async { withTimeout(10_000) { ProjectWatcher(root).changes(quietMillis = 50).first() } }
        delay(300)
        file.delete()
        change.await()
    }

    @Test
    fun `a file deleted and created again is reported`() = runBlocking {
        val file = File(root, "src/again.c").apply { writeText("") }
        val watcher = ProjectWatcher(root)
        val changes = java.util.concurrent.atomic.AtomicInteger()
        val job = launch(Dispatchers.IO) { watcher.changes(quietMillis = 50).collect { changes.incrementAndGet() } }
        delay(300)
        file.delete()
        delay(300)
        file.writeText("")
        withTimeout(10_000) { while (changes.get() < 2) delay(20) }
        job.cancelAndJoin()
    }

    @Test
    fun `build output is ignored`() = runBlocking {
        val change = async { withTimeoutOrNull(1_500) { ProjectWatcher(root).changes(quietMillis = 50).first() } }
        delay(300)
        File(root, "build/main.o").writeText("")
        assertNull(change.await())
    }

    @Test
    fun `stopping while files change leaves no failing thread behind`() = runBlocking {
        val failures = java.util.Collections.synchronizedList(mutableListOf<Throwable>())
        val previous = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { _, e -> failures += e }
        try {
            repeat(5) { round ->
                val job = launch(Dispatchers.IO) { ProjectWatcher(root).changes(quietMillis = 10).collect {} }
                delay(100)
                repeat(20) { i ->
                    File(root, "src/r$round-$i").mkdirs()
                    File(root, "src/r$round-$i/f.c").writeText("")
                }
                File(root, "src").listFiles().orEmpty().filter { it.name.startsWith("r$round-") }.forEach { it.deleteRecursively() }
                job.cancelAndJoin()
            }
            delay(300) // the reader threads end after the service closes
            assertTrue(failures.isEmpty(), "uncaught: $failures")
        } finally {
            Thread.setDefaultUncaughtExceptionHandler(previous)
        }
    }

    @Test
    fun `ignored paths`() {
        val base = root.toPath()
        assertTrue(ProjectWatcher.isIgnored(base, base.resolve("build/debug")))
        assertTrue(ProjectWatcher.isIgnored(base, base.resolve(".git/objects")))
        assertTrue(ProjectWatcher.isIgnored(base, base.resolve("src/.main.c.nf-save")))
        assertFalse(ProjectWatcher.isIgnored(base, base.resolve("src/build")))
        assertFalse(ProjectWatcher.isIgnored(base, base))
        assertFalse(ProjectWatcher.isIgnored(base, base.resolve("..notes")), "a name starting with two dots is inside")
        assertTrue(ProjectWatcher.isIgnored(base, base.resolve("../elsewhere")))
    }
}
