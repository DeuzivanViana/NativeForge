package io.nativeforge.core.packages

import io.nativeforge.core.packages.install.InstalledPackageDatabase
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.net.HttpClient
import io.nativeforge.core.packages.source.PackageSource
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.ToolchainLayout
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.security.MessageDigest
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue

/**
 * Package archives are streamed to the cache before their checksum is checked: a server that
 * sends more than the index announced (a broken mirror, a captive portal) must not fill the
 * phone's storage, and a long download shows how far it got.
 */
class PackageDownloadTest {

    private val root: File = Files.createTempDirectory("nf-download").toFile()
    private val downloads get() = File(ToolchainLayout(root).filesDir, "cache/packages")

    private val archive: ByteArray = ByteArrayOutputStream().also { bytes ->
        ZipOutputStream(bytes).use { out ->
            out.putNextEntry(ZipEntry("include/a.h"))
            out.write("int a(void);\n".toByteArray())
            out.closeEntry()
        }
    }.toByteArray()

    private val sha256 = MessageDigest.getInstance("SHA-256").digest(archive).joinToString("") { "%02x".format(it) }

    /** Serves [body] in 64 KiB pieces, reporting progress after each like the real client. */
    private class FakeHttp(private val body: (String) -> ByteArray) : HttpClient {
        var progressCalls = 0
        override suspend fun getBytes(url: String): ByteArray = throw IOException("not used")
        override suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit) {
            val bytes = body(url)
            val partial = File(destination.path + ".part")
            destination.parentFile?.mkdirs()
            try {
                partial.outputStream().use { out ->
                    var written = 0
                    while (written < bytes.size) {
                        val count = minOf(64 * 1024, bytes.size - written)
                        out.write(bytes, written, count)
                        written += count
                        progressCalls++
                        onProgress(written.toLong(), bytes.size.toLong())
                    }
                }
            } catch (e: Throwable) {
                partial.delete()
                throw e
            }
            partial.renameTo(destination)
        }
    }

    private fun manager(http: HttpClient, vararg packages: PackageInfo) = PackageManager(
        sources = listOf(object : PackageSource {
            override val id = "repo"
            override val displayName = "Repo"
            override suspend fun fetchIndex(abi: Abi) = packages.toList()
        }),
        http = http,
        layout = ToolchainLayout(root).also { it.androidLibrariesDir.mkdirs() },
        database = InstalledPackageDatabase(File(root, "installed.json")),
        abi = Abi.ARM64_V8A,
    )

    private fun library(name: String, sizeBytes: Long?, sha: String = sha256) = PackageInfo(
        name = name, version = "1", architecture = "aarch64",
        downloadUrl = "https://example.invalid/$name.zip", sha256 = sha, sizeBytes = sizeBytes,
        format = ArchiveFormat.ZIP, target = InstallTarget.ISOLATED, sourceId = "repo",
    )

    @Test
    fun `an archive much larger than the index says is stopped and leaves nothing behind`() = runBlocking {
        val endless = FakeHttp { ByteArray(8 * 1024 * 1024) }
        val manager = manager(endless, library("liba", sizeBytes = archive.size.toLong()))

        val events = manager.install(listOf("liba")).toList()

        val failed = assertIs<InstallEvent.Failed>(events.last())
        assertTrue("larger than" in failed.error.message, failed.error.message)
        // Stopped soon after the announced size and its slack (about 1 MiB), not after all 8 MiB.
        assertTrue(endless.progressCalls <= 20, "read ${endless.progressCalls} pieces of 64 KiB")
        assertEquals(emptyList(), downloads.list()?.toList().orEmpty())
        assertEquals(emptyList(), manager.installed.value)
    }

    @Test
    fun `an archive of the announced size installs, and one without a size in the index too`() = runBlocking {
        val http = FakeHttp { archive }
        val manager = manager(http, library("liba", sizeBytes = archive.size.toLong()), library("libb", sizeBytes = null))

        assertIs<InstallEvent.Completed>(manager.install(listOf("liba", "libb")).toList().last())
        assertEquals(setOf("liba", "libb"), manager.installed.value.map { it.info.name }.toSet())
    }

    @Test
    fun `a long download reports its progress a bounded number of times, ending with the total`() = runBlocking {
        val big = ByteArray(20 * 1024 * 1024) // 320 pieces of 64 KiB
        val http = FakeHttp { big }
        // The checksum does not match: only the download matters here.
        val manager = manager(http, library("big", sizeBytes = big.size.toLong(), sha = "0".repeat(64)))

        val progress = manager.install(listOf("big")).toList().filterIsInstance<InstallEvent.Downloading>()

        assertEquals(0L, progress.first().bytesRead)
        assertEquals(big.size.toLong(), progress.last().bytesRead)
        assertTrue(progress.size in 10..110, "${progress.size} progress events")
        assertEquals(progress.map { it.bytesRead }.sorted(), progress.map { it.bytesRead })
    }
}
