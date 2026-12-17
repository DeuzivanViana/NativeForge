package io.nativeforge.core.toolchain

import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.channels.FileChannel

/** The functions and variables an ELF shared library exports, read from its `.dynsym` table. */
object ElfSymbols {

    private const val SHT_DYNSYM = 11
    private const val STB_GLOBAL = 1
    private const val STB_WEAK = 2
    private const val STB_GNU_UNIQUE = 10
    private const val STV_DEFAULT = 0
    private const val STV_PROTECTED = 3

    /** Symbols that linkers add to every library; sharing them says nothing about the API. */
    private val LINKER_SYMBOLS = setOf("_end", "_edata", "_etext", "__bss_start", "_init", "_fini")

    /**
     * Names of the defined, visible global and weak symbols of [file]; null when it is not a
     * little-endian ELF file or has no `.dynsym` section header. The file is mapped, not read.
     */
    fun exported(file: File): Set<String>? = runCatching {
        RandomAccessFile(file, "r").use { raf ->
            parse(raf.channel.map(FileChannel.MapMode.READ_ONLY, 0, raf.length()))
        }
    }.getOrNull()

    fun exported(bytes: ByteArray): Set<String>? = runCatching { parse(ByteBuffer.wrap(bytes)) }.getOrNull()

    private fun parse(data: ByteBuffer): Set<String>? {
        if (data.limit() < 52 || data.get(0) != 0x7f.toByte() || data.get(1) != 'E'.code.toByte() ||
            data.get(2) != 'L'.code.toByte() || data.get(3) != 'F'.code.toByte()
        ) return null
        val is64 = when (data.get(4).toInt()) {
            1 -> false
            2 -> true
            else -> return null
        }
        if (data.get(5).toInt() != 1) return null
        val b = data.order(ByteOrder.LITTLE_ENDIAN)
        fun address(offset: Int): Int = if (is64) b.getLong(offset).toInt() else b.getInt(offset)

        val shoff = address(if (is64) 0x28 else 0x20)
        val shentsize = b.getShort(if (is64) 0x3A else 0x2E).toInt() and 0xffff
        val shnum = b.getShort(if (is64) 0x3C else 0x30).toInt() and 0xffff
        if (shoff == 0 || shnum == 0) return null

        data class Section(val type: Int, val offset: Int, val size: Int, val link: Int, val entsize: Int)
        fun section(index: Int): Section {
            val base = shoff + index * shentsize
            return if (is64) {
                Section(b.getInt(base + 4), address(base + 24), address(base + 32), b.getInt(base + 40), address(base + 56))
            } else {
                Section(b.getInt(base + 4), b.getInt(base + 16), b.getInt(base + 20), b.getInt(base + 24), b.getInt(base + 36))
            }
        }
        val symtab = (0 until shnum).map(::section).firstOrNull { it.type == SHT_DYNSYM } ?: return null
        val strtab = section(symtab.link)
        val entsize = symtab.entsize.takeIf { it > 0 } ?: if (is64) 24 else 16

        fun string(index: Int): String {
            val start = strtab.offset + index
            var end = start
            while (b.get(end) != 0.toByte()) end++
            return String(ByteArray(end - start) { b.get(start + it) }, Charsets.UTF_8)
        }
        val names = LinkedHashSet<String>()
        for (i in 1 until symtab.size / entsize) {
            val base = symtab.offset + i * entsize
            val name = b.getInt(base)
            val info = b.get(base + if (is64) 4 else 12).toInt() and 0xff
            val other = b.get(base + if (is64) 5 else 13).toInt() and 0x3
            val section = b.getShort(base + if (is64) 6 else 14).toInt() and 0xffff
            val binding = info shr 4
            if (section == 0 || binding !in setOf(STB_GLOBAL, STB_WEAK, STB_GNU_UNIQUE)) continue
            if (other != STV_DEFAULT && other != STV_PROTECTED) continue
            val text = string(name)
            if (text.isNotEmpty() && text !in LINKER_SYMBOLS) names += text
        }
        return names
    }
}
