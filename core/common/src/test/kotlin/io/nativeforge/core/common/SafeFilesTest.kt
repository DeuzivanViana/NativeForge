package io.nativeforge.core.common

import java.io.File
import java.nio.file.Files
import java.nio.file.attribute.PosixFilePermissions
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class SafeFilesTest {
    private val root: File = Files.createTempDirectory("nf-safe").toFile()

    @Test
    fun `deleting a tree never follows links`() {
        val precious = File(root, "precious").apply { mkdirs() }
        File(precious, "keep.txt").writeText("keep")
        val project = File(root, "project").apply { mkdirs() }
        File(project, "main.c").writeText("int main(){}")
        Files.createSymbolicLink(File(project, "link").toPath(), precious.toPath())

        assertTrue(SafeFiles.deleteTree(project))
        assertFalse(project.exists())
        assertEquals("keep", File(precious, "keep.txt").readText())
    }

    @Test
    fun `regular files skip links and resolveInside rejects escapes`() {
        val assets = File(root, "assets").apply { mkdirs() }
        File(assets, "a.png").writeText("x")
        val secret = File(root, "secret.p12").apply { writeText("key") }
        Files.createSymbolicLink(File(assets, "b.png").toPath(), secret.toPath())
        assertEquals(listOf("a.png"), SafeFiles.regularFiles(assets).map { it.name })
        assertNull(SafeFiles.resolveInside(assets, "../secret.p12"))
        assertNull(SafeFiles.resolveInside(assets, "b.png"))
        assertEquals(File(assets, "a.png"), SafeFiles.resolveInside(assets, "a.png"))
    }

    @Test
    fun `atomic writes replace the content, keep the executable bit and leave no temporary file`() {
        val dir = java.nio.file.Files.createTempDirectory("nf-atomic").toFile()
        val file = File(dir, "run.sh").apply { writeText("old"); setExecutable(true) }
        SafeFiles.writeTextAtomically(file, "new")
        kotlin.test.assertEquals("new", file.readText())
        kotlin.test.assertTrue(file.canExecute())
        kotlin.test.assertEquals(listOf("run.sh"), dir.list()!!.toList())

        val created = File(dir, "sub/new.c")
        SafeFiles.writeTextAtomically(created, "int x;")
        kotlin.test.assertEquals("int x;", created.readText())
    }

    @Test
    fun `a linked assets folder gives no files`() {
        val keys = File(root, "keys").apply { mkdirs() }
        File(keys, "upload.p12").writeText("key")
        val assets = File(root, "linked-assets")
        Files.createSymbolicLink(assets.toPath(), keys.toPath())
        assertEquals(emptyList(), SafeFiles.regularFiles(assets))
    }

    @Test
    fun `concurrent atomic writes of one file never fail or mix contents`() {
        val dir = Files.createTempDirectory("nf-atomic-race").toFile()
        val file = File(dir, "main.c")
        val texts = (0 until 8).map { n -> "x".repeat(10_000 + n) }
        val errors = java.util.concurrent.ConcurrentLinkedQueue<Throwable>()
        val threads = texts.map { text ->
            Thread {
                repeat(25) { runCatching { SafeFiles.writeTextAtomically(file, text) }.onFailure { errors += it } }
            }
        }
        threads.forEach(Thread::start)
        threads.forEach(Thread::join)
        assertTrue(errors.isEmpty(), errors.joinToString { it.toString() })
        assertTrue(file.readText() in texts)
        assertEquals(listOf("main.c"), dir.list()!!.toList())
    }

    @Test
    fun `atomic writes go through a symbolic link`() {
        val dir = java.nio.file.Files.createTempDirectory("nf-atomic-link").toFile()
        val target = File(dir, "real.c").apply { writeText("old") }
        val link = File(dir, "link.c")
        java.nio.file.Files.createSymbolicLink(link.toPath(), target.toPath())
        SafeFiles.writeTextAtomically(link, "new")
        kotlin.test.assertTrue(java.nio.file.Files.isSymbolicLink(link.toPath()))
        kotlin.test.assertEquals("new", target.readText())
    }

    @Test
    fun `atomic byte writes keep the executable bit and the other permissions`() {
        val dir = Files.createTempDirectory("nf-atomic-perm").toFile()
        val script = File(dir, "build.sh").apply { writeText("#!/bin/sh\necho old\n") }
        val mode = PosixFilePermissions.fromString("rwxr-x---")
        val posix = runCatching { Files.setPosixFilePermissions(script.toPath(), mode) }.isSuccess
        if (!posix) script.setExecutable(true)

        val bytes = "#!/bin/sh\necho new\n".toByteArray()
        SafeFiles.writeBytesAtomically(script, bytes)
        assertContentEquals(bytes, script.readBytes())
        assertTrue(script.canExecute())
        if (posix) assertEquals(mode, Files.getPosixFilePermissions(script.toPath()))

        SafeFiles.writeTextAtomically(script, "#!/bin/sh\necho text\n")
        assertEquals("#!/bin/sh\necho text\n", script.readText())
        assertTrue(script.canExecute())
        if (posix) assertEquals(mode, Files.getPosixFilePermissions(script.toPath()))

        val plain = File(dir, "notes.txt").apply { writeText("old") }
        SafeFiles.writeBytesAtomically(plain, "new".toByteArray())
        assertFalse(plain.canExecute())

        val created = File(dir, "sub/new.bin")
        SafeFiles.writeBytesAtomically(created, byteArrayOf(0, 1, 2))
        assertContentEquals(byteArrayOf(0, 1, 2), created.readBytes())
        assertEquals(listOf("build.sh", "notes.txt", "sub"), dir.list()!!.sorted())
    }

    @Test
    fun `writeTextIfChanged leaves an unchanged file alone and rewrites a changed one`() {
        val dir = Files.createTempDirectory("nf-if-changed").toFile()
        val file = File(dir, "gen/clang.cfg")
        assertTrue(SafeFiles.writeTextIfChanged(file, "--sysroot=/a\n"), "a missing file is written")
        assertEquals("--sysroot=/a\n", file.readText())

        val stamp = file.lastModified() - 10_000
        file.setLastModified(stamp)
        assertFalse(SafeFiles.writeTextIfChanged(file, "--sysroot=/a\n"))
        assertEquals(stamp, file.lastModified())

        assertTrue(SafeFiles.writeTextIfChanged(file, "--sysroot=/b\n"))
        assertEquals("--sysroot=/b\n", file.readText())
        assertTrue(file.lastModified() > stamp)
        // Same length, different bytes.
        assertTrue(SafeFiles.writeTextIfChanged(file, "--sysroot=/c\n"))
        assertEquals("--sysroot=/c\n", file.readText())
        assertEquals(listOf("clang.cfg"), file.parentFile.list()!!.toList())
    }

    @Test
    fun `resolveInside follows links to files that do not exist yet`() {
        val base = java.nio.file.Files.createTempDirectory("nf-links").toFile()
        val root = File(base, "root").apply { mkdirs() }
        fun link(name: String, target: String) = java.nio.file.Files.createSymbolicLink(File(root, name).toPath(), java.nio.file.Paths.get(target))
        link("out", File(base, "planted").path)
        link("up", "../planted")
        link("program", "build/program")
        link("absolute", File(root, "build/later").canonicalPath)
        link("chain", "up")
        link("loop", "loop")
        for (name in listOf("out", "up", "chain", "loop", "up/file.txt")) assertNull(SafeFiles.resolveInside(root, name), name)
        // A program link is there before the first build makes its target.
        for (name in listOf("program", "absolute", "new/file.txt")) assertEquals(File(root, name), SafeFiles.resolveInside(root, name))
    }
}
