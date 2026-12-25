package io.nativeforge.core.toolchain

import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFalse

class SpawnLibraryTest {
    private val root = Files.createTempDirectory("nf-spawn").toFile()
    private val layout = ToolchainLayout(File(root, "files")).also { it.ensureDirectories() }
    private val app = File(root, "app").apply { mkdirs() }
    private val installed = File(layout.libDir, SpawnLibrary.NAME)
    private val ours = library(0x4000, "ours")

    @AfterTest
    fun cleanUp() {
        root.deleteRecursively()
    }

    /** A 64-bit ELF file with one PT_LOAD segment, told apart by [mark]. */
    private fun library(alignment: Long, mark: String): ByteArray {
        val b = ByteBuffer.allocate(64 + 56).order(ByteOrder.LITTLE_ENDIAN)
        b.put(byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), 2, 1, 1))
        b.putLong(0x20, 64).putShort(0x36, 56).putShort(0x38, 1)
        b.putInt(64, 1).putLong(64 + 40, 0x100).putLong(64 + 48, alignment)
        return b.array() + mark.toByteArray()
    }

    @Test
    fun `a build and a terminal replace a library for 4 KB pages`() {
        File(app, SpawnLibrary.NAME).writeBytes(ours)
        val prepare = listOf(
            { ClangToolchain(layout, Abi.ARM64_V8A, nativeLibraries = app).prepare() },
            { ShellSetup(layout, app).prepare() },
        )
        for (step in prepare) {
            installed.writeBytes(library(0x1000, "termux"))
            step()
            assertContentEquals(ours, installed.readBytes())
        }
        assertEquals(listOf(SpawnLibrary.NAME), layout.libDir.list().orEmpty().toList(), "nothing else is left behind")
    }

    @Test
    fun `a library that is ready stays`() {
        File(app, SpawnLibrary.NAME).writeBytes(ours)
        val newer = library(0x4000, "newer")
        installed.writeBytes(newer)
        assertFalse(SpawnLibrary.update(layout.libDir, app))
        assertContentEquals(newer, installed.readBytes())
    }

    @Test
    fun `nothing happens without the package or without a replacement`() {
        assertFalse(SpawnLibrary.update(layout.libDir, app))
        val termux = library(0x1000, "termux")
        installed.writeBytes(termux)
        assertFalse(SpawnLibrary.update(layout.libDir, app))
        assertFalse(SpawnLibrary.update(layout.libDir, null))
        assertContentEquals(termux, installed.readBytes())
        installed.delete()
        File(app, SpawnLibrary.NAME).writeBytes(ours)
        assertFalse(SpawnLibrary.update(layout.libDir, app))
        assertFalse(installed.exists())
    }
}
