package io.nativeforge.core.packages

import io.nativeforge.core.packages.install.InstalledPackageDatabase
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.net.HttpClient
import io.nativeforge.core.packages.source.PackageSource
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.ToolchainLayout
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.runBlocking
import java.io.File
import java.io.IOException
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

/** A refresh that is cancelled (its screen closed) is not a failed source and leaves the catalog alone. */
class PackageManagerCancellationTest {

    private val root: File = Files.createTempDirectory("nf-pm-cancel").toFile()

    private fun info(name: String, sourceId: String) = PackageInfo(
        name = name, version = "1", architecture = "aarch64", downloadUrl = "https://example.invalid/$name",
        format = ArchiveFormat.DEB, target = InstallTarget.PREFIX, sourceId = sourceId,
    )

    private val started = CompletableDeferred<Unit>()
    private var hang = false
    private var laterFetches = 0

    private val first = object : PackageSource {
        override val id = "first"
        override val displayName = "First"
        override suspend fun fetchIndex(abi: Abi): List<PackageInfo> {
            if (hang) {
                started.complete(Unit)
                awaitCancellation()
            }
            return listOf(info("raylib", id))
        }
    }

    private val second = object : PackageSource {
        override val id = "second"
        override val displayName = "Second"
        override suspend fun fetchIndex(abi: Abi): List<PackageInfo> {
            laterFetches++
            return listOf(info("clang", id))
        }
    }

    private val manager = PackageManager(
        sources = listOf(first, second),
        http = object : HttpClient {
            override suspend fun getBytes(url: String): ByteArray = throw IOException("offline")
            override suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit) = throw IOException("offline")
        },
        layout = ToolchainLayout(root),
        database = InstalledPackageDatabase(File(root, "installed.json")),
        abi = Abi.ARM64_V8A,
    )

    @Test
    fun `a cancelled refresh keeps the catalog and stops`() = runBlocking {
        manager.refresh()
        val before = manager.catalog.value
        assertEquals(listOf("clang", "raylib"), before.map { it.name })
        laterFetches = 0

        hang = true
        val refresh = async { manager.refresh() }
        started.await()
        refresh.cancel()
        assertFailsWith<CancellationException> { refresh.await() }

        assertEquals(before, manager.catalog.value)
        assertEquals(0, laterFetches, "the sources after the cancelled one are not read")
    }

    @Test
    fun `a cancelled source refresh keeps the catalog`() = runBlocking {
        manager.refresh()
        val before = manager.catalog.value

        hang = true
        val refresh = async { manager.refreshSource("first") }
        started.await()
        refresh.cancel()
        assertFailsWith<CancellationException> { refresh.await() }
        assertEquals(before, manager.catalog.value)
    }
}
