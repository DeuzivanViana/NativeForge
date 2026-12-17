package io.nativeforge.core.toolchain

import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Builds tiny ELF shared libraries for tests: a soname and a `.dynsym` table. */
object TestLibrary {

    /**
     * A little-endian ELF file with a PT_DYNAMIC segment holding [soname], and section headers
     * for `.dynsym` and `.dynstr` listing [exported] (defined global functions), [imported]
     * (undefined) and [local] (defined, local binding) symbols.
     */
    fun build(
        soname: String?,
        exported: List<String> = emptyList(),
        imported: List<String> = emptyList(),
        local: List<String> = emptyList(),
        is64: Boolean = true,
    ): ByteArray {
        val strings = ByteArrayOutputStream().apply { write(0) }
        fun add(s: String): Int = strings.size().also { strings.write(s.toByteArray()); strings.write(0) }
        val sonameIndex = soname?.let(::add)
        // name, info (binding << 4 | type), section index
        val symbols = listOf(Triple(0, 0, 0)) +
            exported.map { Triple(add(it), 0x12, 1) } +
            imported.map { Triple(add(it), 0x12, 0) } +
            local.map { Triple(add(it), 0x02, 1) }
        val stringBytes = strings.toByteArray()

        val headerSize = if (is64) 64 else 52
        val phentsize = if (is64) 56 else 32
        val symentsize = if (is64) 24 else 16
        val shentsize = if (is64) 64 else 40
        val entrySize = if (is64) 16 else 8
        val dyn = listOfNotNull(sonameIndex?.let { 14L to it.toLong() }) + listOf(5L to 0L, 0L to 0L)

        fun align(n: Int) = (n + 7) / 8 * 8
        val strOffset = headerSize + 2 * phentsize
        val symOffset = align(strOffset + stringBytes.size)
        val dynOffset = align(symOffset + symbols.size * symentsize)
        val shOffset = align(dynOffset + dyn.size * entrySize)
        val total = shOffset + 3 * shentsize

        val b = ByteBuffer.allocate(total).order(ByteOrder.LITTLE_ENDIAN)
        b.put(byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), if (is64) 2 else 1, 1, 1))
        if (is64) {
            b.putLong(0x20, headerSize.toLong()); b.putLong(0x28, shOffset.toLong())
            b.putShort(0x36, phentsize.toShort()); b.putShort(0x38, 2)
            b.putShort(0x3A, shentsize.toShort()); b.putShort(0x3C, 3)
        } else {
            b.putInt(0x1C, headerSize); b.putInt(0x20, shOffset)
            b.putShort(0x2A, phentsize.toShort()); b.putShort(0x2C, 2)
            b.putShort(0x2E, shentsize.toShort()); b.putShort(0x30, 3)
        }
        fun phdr(index: Int, type: Int, offset: Long, size: Long) {
            val base = headerSize + index * phentsize
            b.putInt(base, type)
            if (is64) {
                b.putLong(base + 8, offset); b.putLong(base + 16, offset); b.putLong(base + 32, size)
            } else {
                b.putInt(base + 4, offset.toInt()); b.putInt(base + 8, offset.toInt()); b.putInt(base + 16, size.toInt())
            }
        }
        phdr(0, 1, 0, total.toLong())
        phdr(1, 2, dynOffset.toLong(), (dyn.size * entrySize).toLong())
        b.position(strOffset); b.put(stringBytes)
        symbols.forEachIndexed { i, (name, info, section) ->
            val base = symOffset + i * symentsize
            b.putInt(base, name)
            if (is64) {
                b.put(base + 4, info.toByte()); b.putShort(base + 6, section.toShort())
            } else {
                b.put(base + 12, info.toByte()); b.putShort(base + 14, section.toShort())
            }
        }
        b.position(dynOffset)
        dyn.forEach { (tag, value) ->
            val v = if (tag == 5L) strOffset.toLong() else value
            if (is64) b.putLong(tag).putLong(v) else b.putInt(tag.toInt()).putInt(v.toInt())
        }
        fun shdr(index: Int, type: Int, offset: Int, size: Int, link: Int, entsize: Int) {
            val base = shOffset + index * shentsize
            b.putInt(base + 4, type)
            if (is64) {
                b.putLong(base + 24, offset.toLong()); b.putLong(base + 32, size.toLong())
                b.putInt(base + 40, link); b.putLong(base + 56, entsize.toLong())
            } else {
                b.putInt(base + 16, offset); b.putInt(base + 20, size)
                b.putInt(base + 24, link); b.putInt(base + 36, entsize)
            }
        }
        shdr(1, 11, symOffset, symbols.size * symentsize, link = 2, entsize = symentsize)
        shdr(2, 3, strOffset, stringBytes.size, link = 0, entsize = 0)
        return b.array()
    }
}
