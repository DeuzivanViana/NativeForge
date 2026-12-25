package io.nativeforge.core.toolchain

import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.FileChannel

/**
 * Tells whether a native library works on phones with 16 KB memory pages, which Google Play
 * requires of 64-bit ones (https://developer.android.com/guide/practices/page-sizes).
 * `.github/scripts/check-page-size.py` applies the same rules to built APKs.
 */
object ElfPageAlignment {
    private const val PAGE = 16384L
    private const val PT_LOAD = 1
    private const val PT_GNU_RELRO = 0x6474e552

    /** Null when [file] is not a 64-bit ELF file (32-bit phones only have 4 KB pages) or is damaged. */
    fun isReady(file: File): Boolean? = runCatching {
        RandomAccessFile(file, "r").use { raf ->
            check(raf.channel.map(FileChannel.MapMode.READ_ONLY, 0, raf.length()))
        }
    }.getOrNull()

    fun isReady(bytes: ByteArray): Boolean? = runCatching { check(ByteBuffer.wrap(bytes)) }.getOrNull()

    private class Segment(val type: Int, val start: Long, val end: Long, val alignment: Long)

    private fun check(data: ByteBuffer): Boolean? {
        if (data.limit() < 64 || data.get(0) != 0x7f.toByte() || data.get(1) != 'E'.code.toByte() ||
            data.get(2) != 'L'.code.toByte() || data.get(3) != 'F'.code.toByte()
        ) return null
        // 64-bit, little-endian.
        if (data.get(4).toInt() != 2 || data.get(5).toInt() != 1) return null
        val b = data.order(ByteOrder.LITTLE_ENDIAN)
        val phoff = b.getLong(0x20).toInt()
        val phentsize = b.getShort(0x36).toInt() and 0xffff
        val phnum = b.getShort(0x38).toInt() and 0xffff
        val segments = (0 until phnum).map { i ->
            val base = phoff + i * phentsize
            val address = b.getLong(base + 16)
            Segment(b.getInt(base), address, address + b.getLong(base + 40), b.getLong(base + 48))
        }
        val loads = segments.filter { it.type == PT_LOAD }.ifEmpty { return null }
        if (loads.any { it.alignment < PAGE }) return false
        // The linker makes whole pages read-only: data after the end, in the same page, would be too.
        val relroEnd = segments.firstOrNull { it.type == PT_GNU_RELRO }?.end ?: return true
        return relroEnd % PAGE == 0L || loads.none { relroEnd > it.start && relroEnd < it.end }
    }
}
