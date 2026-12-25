package io.nativeforge.core.toolchain

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class ElfPageAlignmentTest {
    private class Segment(val type: Int, val address: Long, val size: Long, val alignment: Long)

    private fun elf(vararg segments: Segment, is64: Boolean = true): ByteArray {
        val header = if (is64) 64 else 52
        val entry = if (is64) 56 else 32
        val b = ByteBuffer.allocate(header + segments.size * entry).order(ByteOrder.LITTLE_ENDIAN)
        b.put(byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), if (is64) 2 else 1, 1, 1))
        if (is64) b.putLong(0x20, header.toLong()) else b.putInt(0x1C, header)
        b.putShort(if (is64) 0x36 else 0x2A, entry.toShort())
        b.putShort(if (is64) 0x38 else 0x2C, segments.size.toShort())
        segments.forEachIndexed { i, segment ->
            val base = header + i * entry
            b.putInt(base, segment.type)
            if (is64) {
                b.putLong(base + 16, segment.address)
                b.putLong(base + 40, segment.size)
                b.putLong(base + 48, segment.alignment)
            } else {
                b.putInt(base + 8, segment.address.toInt())
                b.putInt(base + 20, segment.size.toInt())
                b.putInt(base + 28, segment.alignment.toInt())
            }
        }
        return b.array()
    }

    private fun load(address: Long, size: Long, alignment: Long = 0x4000) = Segment(1, address, size, alignment)
    private fun relro(address: Long, size: Long) = Segment(0x6474e552, address, size, 1)

    @Test
    fun `every segment must be aligned to 16 KB or more`() {
        assertEquals(true, ElfPageAlignment.isReady(elf(load(0, 0x100), load(0x4100, 0x100))))
        assertEquals(true, ElfPageAlignment.isReady(elf(load(0, 0x100, 0x10000))))
        assertEquals(false, ElfPageAlignment.isReady(elf(load(0, 0x100), load(0x1100, 0x100, 0x1000))))
    }

    /** The examples of https://developer.android.com/guide/practices/page-sizes. */
    @Test
    fun `no writable data may share the last page of the read-only relocations`() {
        val code = load(0, 0xcfaf0)
        assertEquals(false, ElfPageAlignment.isReady(elf(code, load(0xdfaf0, 0x4510), relro(0xdfaf0, 0x1510))))
        assertEquals(true, ElfPageAlignment.isReady(elf(code, load(0xdfaf0, 0x3510), relro(0xdfaf0, 0x510))))
        assertEquals(true, ElfPageAlignment.isReady(elf(load(0, 0x680), load(0x4680, 0x980), relro(0x4680, 0x980))))
    }

    @Test
    fun `other files are not judged`() {
        assertNull(ElfPageAlignment.isReady(elf(load(0, 0x100, 0x1000), is64 = false)), "32-bit phones have 4 KB pages")
        assertNull(ElfPageAlignment.isReady("#!/bin/sh\necho hi\n".padEnd(80).toByteArray()))
        assertNull(ElfPageAlignment.isReady(elf(load(0, 0x100)).copyOf(70)), "cut short")
        assertNull(ElfPageAlignment.isReady(elf()), "nothing to load")
    }

    @Test
    fun `a file is read from disk`() {
        val file = Files.createTempFile("nf-align", ".so").toFile()
        try {
            file.writeBytes(elf(load(0, 0x100, 0x1000)))
            assertEquals(false, ElfPageAlignment.isReady(file))
            file.delete()
            assertNull(ElfPageAlignment.isReady(file))
        } finally {
            file.delete()
        }
    }
}
