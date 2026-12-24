package io.nativeforge.core.common

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class ExternalFileNameTest {

    @Test
    fun ordinaryNamesStay() {
        listOf("photo.jpg", "relatório final (2).pdf", "音楽.mp3", "a..b.txt").forEach { assertEquals(it, ExternalFileName.clean(it)) }
    }

    @Test
    fun foldersAreRemoved() {
        assertEquals("passwd", ExternalFileName.clean("../../etc/passwd"))
        assertEquals("evil.so", ExternalFileName.clean("/data/data/app/files/evil.so"))
        assertEquals("evil.exe", ExternalFileName.clean("..\\..\\evil.exe"))
    }

    @Test
    fun namesThatMeanAFolderOrNothingGetADefault() {
        listOf(null, "", "   ", ".", "..", "a/..", "/", "\u0000").forEach { assertEquals(ExternalFileName.DEFAULT, ExternalFileName.clean(it), "$it") }
    }

    @Test
    fun hiddenAndControlCharactersAreRemoved() {
        assertEquals("bashrc", ExternalFileName.clean(".bashrc"))
        assertEquals("ab.txt", ExternalFileName.clean("a\nb\u0000.txt"))
    }

    @Test
    fun longNamesFitInAFileNameAndKeepTheirExtension() {
        val long = ExternalFileName.clean("é".repeat(300) + ".jpeg")
        assertTrue(long.toByteArray().size <= ExternalFileName.MAX_BYTES)
        assertTrue(long.endsWith("é.jpeg"), long)
        // A pair of UTF-16 units is never cut in half.
        assertTrue('\uFFFD' !in String(ExternalFileName.clean("\uD83D\uDCF7".repeat(200)).toByteArray()))
        // An "extension" longer than the limit does not defeat it.
        assertTrue(ExternalFileName.clean("a." + "b".repeat(500)).toByteArray().size <= ExternalFileName.MAX_BYTES)
    }
}
