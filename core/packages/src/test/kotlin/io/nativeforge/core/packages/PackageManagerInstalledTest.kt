package io.nativeforge.core.packages

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.packages.install.ArchiveExtractor
import io.nativeforge.core.packages.install.Checksums
import io.nativeforge.core.packages.install.InstalledPackageDatabase
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.BuildMetadata
import io.nativeforge.core.packages.model.GeneratorMetadata
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.net.HttpClient
import io.nativeforge.core.packages.source.PackageSource
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.ToolchainLayout
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking

/**
 * [PackageManager.installed] is what the editor follows to notice that a project's libraries
 * arrived (and restart clangd with their headers), so it must change after every install.
 */
class PackageManagerInstalledTest {

    private val root: File = Files.createTempDirectory("nf-installed").toFile()

    private fun zip(vararg files: Pair<String, String>): ByteArray {
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(bytes).use { out ->
            files.forEach { (name, text) ->
                out.putNextEntry(ZipEntry(name))
                out.write(text.toByteArray())
                out.closeEntry()
            }
        }
        return bytes.toByteArray()
    }

    private val archives = mapOf(
        "https://example.invalid/liba.zip" to zip("include/a.h" to "int a(void);\n", "lib/liba.a" to "!<arch>\n"),
        "https://example.invalid/libb.zip" to zip("include/b.h" to "int b(void);\n"),
        "https://example.invalid/gen.zip" to zip("include/slint/slint.h" to "", "bin/slint-compiler" to "#!/bin/sh\n"),
    )

    /** Serves the archives; libb's checksum in the index is wrong, so its install fails. */
    private val http = object : HttpClient {
        override suspend fun getBytes(url: String): ByteArray = throw IOException("not used")
        override suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit) {
            destination.parentFile?.mkdirs()
            destination.writeBytes(archives[url] ?: throw IOException("404 $url"))
        }
    }

    private fun sha256(bytes: ByteArray): String {
        val file = File(root, "sum.tmp").apply { writeBytes(bytes) }
        return Checksums.sha256(file).also { file.delete() }
    }

    private fun library(
        name: String,
        sha256: String,
        depends: List<String> = emptyList(),
        build: BuildMetadata = BuildMetadata(),
    ) = PackageInfo(
        name = name, version = "1", architecture = "aarch64", depends = depends,
        downloadUrl = "https://example.invalid/$name.zip", sha256 = sha256,
        format = ArchiveFormat.ZIP, target = InstallTarget.ISOLATED, sourceId = "bundled", build = build,
    )

    private val source = object : PackageSource {
        override val id = "bundled"
        override val displayName = "Bundled"
        override suspend fun fetchIndex(abi: Abi) = listOf(
            library("liba", sha256(archives.getValue("https://example.invalid/liba.zip"))),
            library("libb", "0".repeat(64), depends = listOf("liba")),
            library(
                "gen", sha256(archives.getValue("https://example.invalid/gen.zip")),
                build = BuildMetadata(
                    includeDirs = listOf("include/slint", "../../projects"),
                    // Bundled into exported apps: never a file from outside the package.
                    runtimeLibraries = listOf("lib/libgen.so", "../../signing/export.p12"),
                    generators = listOf(
                        GeneratorMetadata(inputExtension = "slint", program = "bin/slint-compiler"),
                        // A program outside the package's folder is never run.
                        GeneratorMetadata(inputExtension = "evil", program = "../../usr/bin/sh"),
                    ),
                    // Tools (Meson, Cython): scripts inside the package, never outside it.
                    tools = mapOf("meson" to "share/meson/meson.py", "evil" to "../../usr/bin/sh"),
                ),
            ),
        )
    }

    /** Runs instead of the next extraction, to look at the disk (or fail) in the middle of an install. */
    private var duringExtraction: (() -> Unit)? = null

    private val extractor = object : ArchiveExtractor() {
        override fun extract(archive: File, format: ArchiveFormat, destination: File, onRead: (Long) -> Unit, pathMapper: (String) -> String?): List<String> {
            duringExtraction?.invoke()
            return super.extract(archive, format, destination, onRead, pathMapper)
        }
    }

    private val manager = PackageManager(
        sources = listOf(source),
        http = http,
        layout = ToolchainLayout(root).also { it.androidLibrariesDir.mkdirs() },
        database = InstalledPackageDatabase(File(root, "installed.json")),
        abi = Abi.ARM64_V8A,
        extractor = extractor,
    )

    @Test
    fun `a library's headers become build inputs once it is installed`() = runBlocking {
        manager.refreshSource("bundled")
        assertEquals(emptyList(), manager.nativeDependencies(listOf("liba")))

        val events = manager.install(listOf("liba")).toList()
        assertIs<InstallEvent.Completed>(events.last())

        assertEquals(listOf("liba"), manager.installed.value.map { it.info.name })
        val dependency = manager.nativeDependencies(listOf("liba")).single()
        assertEquals(listOf(File(root, "android-libs/liba/include").canonicalPath), dependency.includeDirectories.map { it.canonicalPath })
        assertTrue(File(dependency.includeDirectories.single(), "a.h").isFile)
    }

    @Test
    fun `code generators of a package run from its own folder`() = runBlocking {
        manager.refreshSource("bundled")
        assertIs<InstallEvent.Completed>(manager.install(listOf("gen")).toList().last())

        val generator = manager.nativeDependencies(listOf("gen")).single().generators.single()
        assertEquals("slint", generator.inputExtension)
        assertEquals(File(root, "android-libs/gen/bin/slint-compiler").canonicalPath, generator.program.canonicalPath)
        assertEquals(listOf("{input}", "-o", "{output}"), generator.arguments)
        assertEquals("{name}.h", generator.output)
    }

    @Test
    fun `tools of a package are files inside its own folder`() = runBlocking {
        manager.refreshSource("bundled")
        assertIs<InstallEvent.Completed>(manager.install(listOf("gen")).toList().last())

        val tools = manager.nativeDependencies(listOf("gen")).single().tools
        assertEquals(setOf("meson"), tools.keys)
        assertEquals(File(root, "android-libs/gen/share/meson/meson.py").canonicalPath, tools.getValue("meson").canonicalPath)
    }

    @Test
    fun `libraries installed before a failure are published`() = runBlocking {
        manager.refreshSource("bundled")
        val events = manager.install(listOf("libb")).toList()

        assertIs<InstallEvent.Failed>(events.last())
        assertTrue(events.any { it is InstallEvent.Installed && it.pkg.name == "liba" })
        // The dependency that did install is visible right away, without another install or a restart.
        assertEquals(listOf("liba"), manager.installed.value.map { it.info.name })
        assertEquals(listOf("liba"), manager.nativeDependencies(listOf("liba", "libb")).map { it.name })
    }

    @Test
    fun `uninstalling a package removes its links without emptying what they point to`() = runBlocking {
        manager.refreshSource("bundled")
        assertIs<InstallEvent.Completed>(manager.install(listOf("liba")).toList().last())
        val outside = File(root, "shared-prefix/include").apply { mkdirs() }
        val kept = File(outside, "other-package.h").apply { writeText("keep me") }
        val packageRoot = File(root, "android-libs/liba")
        // Termux packages ship folder links like this one (into the shared prefix).
        val linked = runCatching { Files.createSymbolicLink(File(packageRoot, "share").toPath(), outside.toPath()) }.isSuccess
        if (!linked) return@runBlocking

        assertIs<io.nativeforge.core.common.Outcome.Success<Unit>>(manager.uninstall("liba"))
        assertTrue(!packageRoot.exists())
        assertTrue(kept.isFile, "the link was followed and the shared prefix emptied")
    }

    @Test
    fun `links into the Termux folder left by older installs are fixed when packages load`() = runBlocking {
        val layout = ToolchainLayout(root)
        val cacert = "lib/python3.14/site-packages/pip/_vendor/certifi/cacert.pem"
        val link = File(layout.prefix, cacert).toPath()
        Files.createDirectories(link.parent)
        val linked = runCatching {
            Files.createSymbolicLink(link, java.nio.file.Paths.get("${ToolchainLayout.TERMUX_PREFIX}/etc/tls/cert.pem"))
        }.isSuccess
        if (!linked) return@runBlocking
        val database = InstalledPackageDatabase(File(root, "installed.json"))
        val pip = library("python-pip", "0".repeat(64)).copy(target = InstallTarget.PREFIX, sourceId = "termux")
        database.put(io.nativeforge.core.packages.model.InstalledPackage(pip, layout.prefix.path, listOf(cacert), 0L))

        PackageManager(listOf(source), http, layout, database, Abi.ARM64_V8A).loadInstalled()

        assertEquals(File(layout.prefix, "etc/tls/cert.pem").path, Files.readSymbolicLink(link).toString())
    }

    @Test
    fun `a reinstall whose archive cannot be unpacked no longer counts as installed`() = runBlocking {
        manager.refreshSource("bundled")
        assertIs<InstallEvent.Completed>(manager.install(listOf("liba")).toList().last())

        // Version 2 passes its checksum but is not the format it claims to be.
        val broken = "not an xz archive".toByteArray()
        val brokenHttp = object : HttpClient {
            override suspend fun getBytes(url: String): ByteArray = throw IOException("not used")
            override suspend fun download(url: String, destination: File, onProgress: (Long, Long?) -> Unit) {
                destination.parentFile?.mkdirs()
                destination.writeBytes(broken)
            }
        }
        val newer = object : PackageSource {
            override val id = "bundled"
            override val displayName = "Bundled"
            override suspend fun fetchIndex(abi: Abi) =
                listOf(library("liba", sha256(broken)).copy(version = "2", format = ArchiveFormat.TAR_XZ))
        }
        val layout = ToolchainLayout(root)
        val updater = PackageManager(listOf(newer), brokenHttp, layout, InstalledPackageDatabase(File(root, "installed.json")), Abi.ARM64_V8A)
        updater.loadInstalled()
        updater.refreshSource("bundled")
        assertIs<InstallEvent.Failed>(updater.update(listOf("liba")).toList().last())

        // Its folder is gone, so it must not look installed (and up to date) any more.
        assertEquals(emptyList(), updater.installed.value.map { it.info.name })
        assertTrue(!File(layout.androidLibrariesDir, "liba").exists())
        assertEquals(emptyList(), File(layout.filesDir, "cache/packages").list().orEmpty().toList(), "no archive is left in the cache")
    }

    @Test
    fun `two databases on one file keep each other's packages`() = runBlocking {
        manager.refreshSource("bundled")
        val file = File(root, "shared.json")
        val app = InstalledPackageDatabase(file)
        val terminal = InstalledPackageDatabase(file)
        val pkg = manager.catalog.value.first { it.name == "liba" }
        app.all()
        terminal.put(io.nativeforge.core.packages.model.InstalledPackage(pkg, "/a", emptyList(), 1))
        app.put(io.nativeforge.core.packages.model.InstalledPackage(pkg.copy(name = "other"), "/b", emptyList(), 2))
        assertEquals(listOf("liba", "other"), InstalledPackageDatabase(file).all().map { it.info.name })
        assertTrue(root.list()!!.none { it.endsWith(".tmp") || it.endsWith(".nf-save") }, "no temporary file is left")
    }

    @Test
    fun `an outdated bundled library is reinstalled and named`() = runBlocking {
        manager.refreshSource("bundled")
        assertIs<InstallEvent.Completed>(manager.install(listOf("liba")).toList().last())
        // Nothing changed in the index: nothing to update.
        assertEquals(emptyList(), manager.updateOutdated("bundled"))

        // An app update ships version 2 of the same library.
        val newer = object : PackageSource {
            override val id = "bundled"
            override val displayName = "Bundled"
            override suspend fun fetchIndex(abi: Abi) =
                listOf(library("liba", sha256(archives.getValue("https://example.invalid/liba.zip"))).copy(version = "2"))
        }
        val updater = PackageManager(listOf(newer), http, ToolchainLayout(root), InstalledPackageDatabase(File(root, "installed.json")), Abi.ARM64_V8A)
        updater.loadInstalled()

        assertEquals(listOf("liba"), updater.updateOutdated("bundled"))
        assertEquals(listOf("2"), updater.installed.value.map { it.info.version })
        assertEquals(emptyList(), updater.updateOutdated("bundled"), "once updated, it is up to date")
    }

    @Test
    fun `include folders and runtime libraries of a package are inside its own folder`() = runBlocking {
        manager.refreshSource("bundled")
        assertIs<InstallEvent.Completed>(manager.install(listOf("gen")).toList().last())

        val dependency = manager.nativeDependencies(listOf("gen")).single()
        val own = File(root, "android-libs/gen").canonicalFile
        assertEquals(listOf(File(own, "include/slint")), dependency.includeDirectories.map { it.canonicalFile })
        assertEquals(listOf(File(own, "lib/libgen.so")), dependency.runtimeLibraries.map { it.canonicalFile })
    }

    @Test
    fun `a library being reinstalled is not recorded as installed meanwhile`() = runBlocking {
        manager.refreshSource("bundled")
        manager.install(listOf("liba")).toList()
        // What an app killed at this point finds when it starts again.
        var recorded: Set<String>? = null
        duringExtraction = { recorded = InstalledPackageDatabase(File(root, "installed.json")).names() }
        assertIs<InstallEvent.Completed>(manager.update(listOf("liba")).toList().last())
        assertEquals(emptySet(), recorded)
        assertEquals(listOf("liba"), manager.installed.value.map { it.info.name })
    }

    @Test
    fun `an uninstall that cannot be recorded removes nothing`() = runBlocking {
        manager.refreshSource("bundled")
        manager.install(listOf("liba")).toList()
        // Stands for a full disk: the list of packages cannot be changed.
        File(root, "installed.json.lock").run { delete(); mkdirs() }

        assertIs<Outcome.Failure>(manager.uninstall("liba"))
        assertTrue(File(root, "android-libs/liba/include/a.h").isFile)
    }
}
