package io.nativeforge.core.toolchain

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class ElfSymbolsTest {

    @Test
    fun `exported symbols are the defined global ones`() {
        for (is64 in listOf(true, false)) {
            val elf = TestLibrary.build(
                soname = "liblzma.so.5",
                exported = listOf("lzma_code", "lzma_end"),
                imported = listOf("malloc"),
                local = listOf("helper"),
                is64 = is64,
            )
            assertEquals(setOf("lzma_code", "lzma_end"), ElfSymbols.exported(elf), "64-bit: $is64")
        }
    }

    @Test
    fun `symbols the linker adds to every library do not count`() {
        val elf = TestLibrary.build(soname = "libx.so", exported = listOf("_end", "_edata", "__bss_start", "x_open"))
        assertEquals(setOf("x_open"), ElfSymbols.exported(elf))
    }

    @Test
    fun `a file that is not an ELF library has no known symbols`() {
        assertNull(ElfSymbols.exported("INPUT(-lc++_static)\n".padEnd(64).toByteArray()))
    }
}
