package io.nativeforge.core.packages

import io.nativeforge.core.packages.net.UrlConnectionHttpClient
import kotlin.test.Test
import kotlin.test.assertFailsWith

/** Downloads are trusted through checksums fetched the same way, so only HTTPS is accepted. */
class HttpsOnlyTest {
    @Test
    fun `only absolute https urls are accepted`() {
        UrlConnectionHttpClient.requireHttps("https://packages-cf.termux.dev/apt/termux-main/dists/stable/Release")
        UrlConnectionHttpClient.requireHttps("HTTPS://example.org/index.json")
        listOf(
            "http://packages.termux.dev/x.deb",
            "file:///data/data/x/files/signing/export.p12",
            "ftp://example.org/x",
            "jar:https://example.org/x.jar!/a",
            "https:///no-host",
            "packages/index.json",
            "not a url",
        ).forEach { url -> assertFailsWith<IllegalArgumentException>(url) { UrlConnectionHttpClient.requireHttps(url) } }
    }

    @Test
    fun `a failed download leaves neither the file nor a partial one`() {
        val dir = java.nio.file.Files.createTempDirectory("nf-download").toFile()
        val target = java.io.File(dir, "clang.deb")
        val broken = object : java.io.InputStream() {
            var sent = 0
            override fun read(): Int = if (sent++ < 100_000) 1 else throw java.io.IOException("Connection reset")
        }
        assertFailsWith<java.io.IOException> { UrlConnectionHttpClient.save(broken, target, null, { _, _ -> }) }
        kotlin.test.assertEquals(emptyList(), dir.list()!!.toList())

        UrlConnectionHttpClient.save("complete".byteInputStream(), target, 8, { _, _ -> })
        kotlin.test.assertEquals("complete", target.readText())
        kotlin.test.assertEquals(listOf("clang.deb"), dir.list()!!.toList())
    }
}
