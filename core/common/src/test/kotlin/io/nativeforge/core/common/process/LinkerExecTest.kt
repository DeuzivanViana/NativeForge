package io.nativeforge.core.common.process

import java.io.File
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class LinkerExecTest {
    private val dir = Files.createTempDirectory("nf-linker").toFile().canonicalFile
    private val preload = File("/data/app/nf/lib/libnativeforge_exec.so")
    private val policy = LinkerExec(preload, isAppFile = { it.startsWith(dir.path) })

    @AfterTest
    fun tearDown() {
        dir.deleteRecursively()
    }

    private fun file(name: String, content: ByteArray, executable: Boolean = true) =
        File(dir, name).apply { writeBytes(content); setExecutable(executable) }

    private fun elf(name: String, bits: Int = 64, type: Int = 3) = file(
        name,
        ByteArray(64).also {
            byteArrayOf(0x7F, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), (bits / 32).toByte()).copyInto(it)
            it[16] = type.toByte()
        },
    )

    @Test
    fun `a program goes through the linker`() {
        val clang = elf("clang")
        val started = policy.prepare(listOf(clang.path, "-c", "a b.c"), mapOf("HOME" to "/h"))
        assertEquals(listOf("/system/bin/linker64", clang.path, "-c", "a b.c"), started.command)
        assertEquals(mapOf("HOME" to "/h", "LD_PRELOAD" to preload.path, "NF_SELF_EXE" to clang.path), started.environment)
    }

    @Test
    fun `32-bit programs use the 32-bit linker`() {
        assertEquals("/system/bin/linker", policy.prepare(listOf(elf("clang32", bits = 32).path), emptyMap()).command.first())
    }

    @Test
    fun `a link keeps its name and resolves as the program`() {
        val clang = elf("clang")
        val link = File(dir, "clang++").also { Files.createSymbolicLink(it.toPath(), File("clang").toPath()) }
        val started = policy.prepare(listOf(link.path), emptyMap())
        assertEquals(link.path, started.command[1])
        assertEquals(clang.path, started.environment["NF_SELF_EXE"])
    }

    @Test
    fun `system programs start directly, with the library for the programs they start`() {
        val started = policy.prepare(listOf("/system/bin/sh", "-c", "clang"), mapOf("NF_SELF_EXE" to "/old"))
        assertEquals(listOf("/system/bin/sh", "-c", "clang"), started.command)
        assertEquals(mapOf("LD_PRELOAD" to preload.path), started.environment)
    }

    @Test
    fun `a link to a system program starts directly`() {
        val sh = File(dir, "sh").also { Files.createSymbolicLink(it.toPath(), File("/bin/sh").toPath()) }
        assertEquals(listOf(sh.path), policy.prepare(listOf(sh.path), emptyMap()).command)
    }

    @Test
    fun `scripts start their interpreter`() {
        val python = elf("python")
        val system = file("pkg", "#!/system/bin/sh\necho\n".toByteArray())
        assertEquals(listOf("/system/bin/sh", system.path, "a"), policy.prepare(listOf(system.path, "a"), emptyMap()).command)
        val own = file("meson", "#! ${python.path} -s  -E \nprint()\n".toByteArray())
        val started = policy.prepare(listOf(own.path, "setup"), emptyMap())
        assertEquals(listOf("/system/bin/linker64", python.path, "-s  -E", own.path, "setup"), started.command)
        assertEquals(python.path, started.environment["NF_SELF_EXE"])
        val nested = file("nested", "#!${own.path}".toByteArray())
        assertEquals(
            listOf("/system/bin/linker64", python.path, "-s  -E", own.path, nested.path),
            policy.prepare(listOf(nested.path), emptyMap()).command,
        )
    }

    @Test
    fun `other preloads stay, after ours and without repeats`() {
        val started = policy.prepare(listOf(elf("a").path), mapOf("LD_PRELOAD" to "/system/lib64/liblzma.so:${preload.path}"))
        assertEquals("${preload.path}:/system/lib64/liblzma.so", started.environment["LD_PRELOAD"])
    }

    @Test
    fun `what cannot run is left for the system to refuse`() {
        val loop = file("loop", ByteArray(0)).apply { writeText("#!$path\n"); setExecutable(true) }
        for (path in listOf(
            File(dir, "missing").path,
            elf("static", type = 2).path,
            file("denied", "#!/system/bin/sh\n".toByteArray(), executable = false).path,
            file("text", "echo\n".toByteArray()).path,
            file("cut", ("#!/" + "x".repeat(3000)).toByteArray()).path,
        )) assertEquals(listOf(path), policy.prepare(listOf(path), emptyMap()).command)
        assertEquals(loop.path, policy.prepare(listOf(loop.path), emptyMap()).command.first())
    }

    @Test
    fun `app data is what needs the linker`() {
        for (path in listOf("/data/data/a/files/usr/bin/clang", "/data/user/0/a/files/x", "/mnt/expand/1-2/user/0/a/x")) {
            assertTrue(LinkerExec.isAppDataPath(path), path)
        }
        for (path in listOf("/system/bin/sh", "/data/app/x/lib/arm64/libx.so", "/apex/com.android.runtime/bin/linker64", "/storage/emulated/0/x")) {
            assertFalse(LinkerExec.isAppDataPath(path), path)
        }
    }
}
