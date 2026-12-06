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
}
