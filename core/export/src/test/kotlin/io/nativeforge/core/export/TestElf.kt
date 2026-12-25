package io.nativeforge.core.export

import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Builds tiny ELF files for tests. */
object TestElf {
    /**
     * A minimal little-endian ELF file: one PT_LOAD segment mapping the whole file at address 0,
     * a PT_DYNAMIC segment, the dynamic string table and optional trailing data ([extra]).
     * [alignment] is the page size the segments are linked for (64-bit only).
     */
    fun build(is64: Boolean = true, soname: String? = null, needed: List<String> = emptyList(), extra: String = "", alignment: Long = 0x4000): ByteArray {
        val headerSize = if (is64) 64 else 52
        val phentsize = if (is64) 56 else 32
        val strtabOffset = headerSize + 2 * phentsize
        val strings = ByteArrayOutputStream().apply { write(0) }
        fun add(s: String): Long = strings.size().toLong().also { strings.write(s.toByteArray()); strings.write(0) }
        val dyn = mutableListOf<Pair<Long, Long>>()
        needed.forEach { dyn += 1L to add(it) }
        soname?.let { dyn += 14L to add(it) }
        dyn += 5L to strtabOffset.toLong()
        dyn += 0L to 0L
        val dynOffset = (strtabOffset + strings.size() + 7) / 8 * 8
        val entrySize = if (is64) 16 else 8
        val dynSize = dyn.size * entrySize
        val total = dynOffset + dynSize + extra.length + 1
        val b = ByteBuffer.allocate(total).order(ByteOrder.LITTLE_ENDIAN)
        b.put(byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), if (is64) 2 else 1, 1, 1))
        if (is64) {
            b.putLong(0x20, headerSize.toLong()); b.putShort(0x36, phentsize.toShort()); b.putShort(0x38, 2)
        } else {
            b.putInt(0x1C, headerSize); b.putShort(0x2A, phentsize.toShort()); b.putShort(0x2C, 2)
        }
        fun phdr(index: Int, type: Int, offset: Long, size: Long) {
            val base = headerSize + index * phentsize
            b.putInt(base, type)
            if (is64) {
                b.putLong(base + 8, offset); b.putLong(base + 16, offset); b.putLong(base + 32, size)
                b.putLong(base + 40, size); b.putLong(base + 48, alignment)
            } else {
                b.putInt(base + 4, offset.toInt()); b.putInt(base + 8, offset.toInt()); b.putInt(base + 16, size.toInt())
            }
        }
        phdr(0, 1, 0, total.toLong())
        phdr(1, 2, dynOffset.toLong(), dynSize.toLong())
        b.position(strtabOffset); b.put(strings.toByteArray())
        b.position(dynOffset)
        dyn.forEach { (tag, value) -> if (is64) b.putLong(tag).putLong(value) else b.putInt(tag.toInt()).putInt(value.toInt()) }
        b.put(extra.toByteArray())
        return b.array()
    }
}
