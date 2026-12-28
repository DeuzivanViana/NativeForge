package io.nativeforge.core.common.io

import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class StampedCopyTest {
    private val folder = Files.createTempDirectory("stamped-copy").toFile()
    private var opened = 0

    @AfterTest
    fun cleanUp() {
        folder.deleteRecursively()
    }

    private fun copy(stamp: String, content: String = stamp): File =
        StampedCopy(folder, "template", "apk").get(stamp) { opened++; content.byteInputStream() }

    private fun names() = folder.list().orEmpty().sorted()

    @Test
    fun `copies once for each stamp`() {
        assertEquals("one", copy("1", "one").readText())
        assertEquals("one", copy("1", "never read").readText())
        assertEquals(1, opened)
    }

    @Test
    fun `a new stamp replaces the copy of the old one`() {
        copy("33-100", "old host")
        assertEquals("new host", copy("33-200", "new host").readText())
        assertEquals(listOf("template-33-200.apk"), names())
    }

    @Test
    fun `leaves other files alone`() {
        val other = File(folder, "template.txt").apply { writeText("mine") }
        val sibling = File(folder, "templates-1.apk").apply { writeText("mine") }
        copy("1")
        assertEquals(listOf("mine", "mine"), listOf(other, sibling).map(File::readText))
    }

    @Test
    fun `a copy cut short is not kept`() {
        val broken = object : InputStream() {
            private val start = ByteArrayInputStream(ByteArray(10))
            override fun read(): Int = start.read().also { if (it < 0) throw IOException("no space left") }
        }
        assertFailsWith<IOException> { StampedCopy(folder, "template", "apk").get("1") { broken } }
        assertEquals(emptyList(), names())
        assertEquals("whole", copy("1", "whole").readText())
    }
}
