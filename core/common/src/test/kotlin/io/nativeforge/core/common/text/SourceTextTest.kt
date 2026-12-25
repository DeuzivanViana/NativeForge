package io.nativeforge.core.common.text

import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals

class SourceTextTest {
    private val file = Files.createTempDirectory("nf-text").resolve("main.c").toFile()
    private val latin1 = Charsets.ISO_8859_1

    @Test
    fun `UTF-8 text is read and written as UTF-8`() {
        file.writeText("// ação ✓\r\n")
        assertEquals("// ação ✓\r\n", SourceText.read(file))
        SourceText.write(file, "// não\n")
        assertEquals("// não\n", file.readText())
    }

    @Test
    fun `a Latin-1 file keeps its accents and its encoding`() {
        file.writeBytes("// ação\n".toByteArray(latin1))
        assertEquals("// ação\n", SourceText.read(file))
        SourceText.write(file, "// ação, não\n")
        assertContentEquals("// ação, não\n".toByteArray(latin1), file.readBytes())
    }

    @Test
    fun `every byte survives a round trip`() {
        val bytes = ByteArray(256) { it.toByte() }
        file.writeBytes(bytes)
        SourceText.write(file, SourceText.read(file))
        assertContentEquals(bytes, file.readBytes())
    }

    @Test
    fun `text that Latin-1 cannot hold turns the file into UTF-8`() {
        file.writeBytes("// ação\n".toByteArray(latin1))
        SourceText.write(file, "// ação ✓\n")
        assertEquals("// ação ✓\n", file.readText())
    }

    @Test
    fun `text whose Latin-1 bytes would be read back as UTF-8 is written as UTF-8`() {
        file.writeBytes("é\n".toByteArray(latin1))
        SourceText.write(file, "Ã©\n")
        assertEquals("Ã©\n", SourceText.read(file))
    }

    @Test
    fun `a new file is UTF-8`() {
        SourceText.write(file, "// é\n")
        assertEquals("// é\n", file.readText())
    }
}
