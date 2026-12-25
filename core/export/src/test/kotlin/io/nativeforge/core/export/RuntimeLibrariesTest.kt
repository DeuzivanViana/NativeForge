package io.nativeforge.core.export

import io.nativeforge.core.toolchain.ElfDynamicInfo
import java.io.File
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class RuntimeLibrariesTest {
    private val temp = kotlin.io.path.createTempDirectory("nf-libs").toFile()

    @AfterTest
    fun cleanUp() {
        temp.deleteRecursively()
    }

    @Test
    fun `reads soname and needed entries of 64 and 32 bit files`() {
        for (is64 in listOf(true, false)) {
            val info = ElfDynamicInfo.parse(TestElf.build(is64, soname = "libSDL3.so", needed = listOf("libc++_shared.so", "libm.so")))
            assertEquals(ElfDynamicInfo("libSDL3.so", listOf("libc++_shared.so", "libm.so")), info, "64-bit: $is64")
        }
    }

    @Test
    fun `non elf input is rejected`() {
        assertNull(ElfDynamicInfo.parse("#!/bin/sh\necho hi\n".padEnd(64).toByteArray()))
    }

    @Test
    fun `keeps only libraries reachable from the program, in the original order`() {
        val cxx = lib("libc++_shared.so", TestElf.build(soname = "libc++_shared.so"))
        val sdl = lib("libSDL3.so", TestElf.build(soname = "libSDL3.so", needed = listOf("libc++_shared.so")))
        val lua = lib("liblua5.4.so", TestElf.build(soname = "liblua5.4.so"))
        val box2d = lib("libbox2d.so", TestElf.build(soname = "libbox2d.so"))
        val program = lib("libmain.so", TestElf.build(needed = listOf("libSDL3.so", "libdl.so")))

        assertEquals(listOf(cxx, sdl), RuntimeLibraries.required(program, listOf(cxx, sdl, lua, box2d)))
    }

    @Test
    fun `a C program drops libc++ and unused package libraries`() {
        val cxx = lib("libc++_shared.so", TestElf.build(soname = "libc++_shared.so"))
        val program = lib("hello", TestElf.build(needed = listOf("libc.so")))
        assertEquals(emptyList(), RuntimeLibraries.required(program, listOf(cxx)))
    }

    @Test
    fun `matches a library by its soname when the file name differs`() {
        val png = lib("libpng.so", TestElf.build(soname = "libpng16.so"))
        val program = lib("libmain.so", TestElf.build(needed = listOf("libpng16.so")))
        assertEquals(listOf(png), RuntimeLibraries.required(program, listOf(png)))
    }

    @Test
    fun `keeps libraries opened with dlopen by name`() {
        val vorbis = lib("libvorbisfile.so", TestElf.build(soname = "libvorbisfile.so"))
        val mixer = lib("libSDL3_mixer.so", TestElf.build(soname = "libSDL3_mixer.so", extra = "libvorbisfile.so.3"))
        val program = lib("libmain.so", TestElf.build(needed = listOf("libSDL3_mixer.so")))
        assertEquals(listOf(vorbis, mixer), RuntimeLibraries.required(program, listOf(vorbis, mixer)))
    }

    @Test
    fun `keeps everything when the program cannot be analysed`() {
        val sdl = lib("libSDL3.so", TestElf.build(soname = "libSDL3.so"))
        val program = lib("libmain.so", "not an elf file".toByteArray())
        assertEquals(listOf(sdl), RuntimeLibraries.required(program, listOf(sdl)))
    }

    @Test
    fun `reports needed libraries that neither the app nor android provides`() {
        val sdl = lib("libSDL3.so", TestElf.build(soname = "libSDL3.so", needed = listOf("libc++_shared.so", "libGLESv2.so")))
        val program = lib("libnf_program.so", TestElf.build(needed = listOf("libformw.so.6", "libSDL3.so", "libshim.so", "libc.so")))
        assertEquals(
            listOf("libformw.so.6", "libc++_shared.so"),
            RuntimeLibraries.missing(program, listOf(sdl), provided = setOf("libshim.so")),
        )
    }

    @Test
    fun `a program whose libraries are all bundled misses nothing`() {
        val cxx = lib("libc++_shared.so", TestElf.build(soname = "libc++_shared.so"))
        val png = lib("libpng.so", TestElf.build(soname = "libpng16.so", needed = listOf("libz.so")))
        val program = lib("libmain.so", TestElf.build(needed = listOf("libpng16.so", "libc++_shared.so", "libm.so")))
        assertEquals(emptyList(), RuntimeLibraries.missing(program, listOf(cxx, png)))
        assertEquals(emptyList(), RuntimeLibraries.missing(lib("script", "not an elf".toByteArray()), emptyList()))
    }

    @Test
    fun `names what is bundled but not ready for 16 KB pages`() {
        val old = lib("libold.so", TestElf.build(soname = "libold.so", alignment = 0x1000))
        val unused = lib("libunused.so", TestElf.build(soname = "libunused.so", alignment = 0x1000))
        val sdl = lib("libSDL3.so", TestElf.build(soname = "libSDL3.so"))
        val libraries = listOf(old, unused, sdl)
        val program = lib("libmain.so", TestElf.build(needed = listOf("libold.so", "libSDL3.so")))
        assertEquals(listOf("libold.so"), RuntimeLibraries.notReadyFor16Kb(program, libraries))
        val oldProgram = lib("libmain.so", TestElf.build(needed = listOf("libSDL3.so"), alignment = 0x1000))
        assertEquals(listOf("libmain.so"), RuntimeLibraries.notReadyFor16Kb(oldProgram, libraries))
    }

    private fun lib(name: String, bytes: ByteArray) = File(temp, name).apply { writeBytes(bytes) }
}
