package io.nativeforge.core.packages

import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.packages.source.PackageIndex
import io.nativeforge.core.toolchain.AndroidSystemLibraries
import io.nativeforge.core.toolchain.ElfDynamicInfo
import kotlinx.serialization.json.Json
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import org.apache.commons.compress.compressors.xz.XZCompressorInputStream
import java.io.File
import kotlin.test.Test
import kotlin.test.assertTrue
import kotlin.test.fail

/**
 * Checks every bundled library archive, for every ABI, against what an exported app can load:
 * an exported app contains only the program, the packages' shared libraries and libc++_shared,
 * and the device's own system libraries. Anything else (such as a Termux library from the
 * toolchain folder) runs in the IDE but stops the exported app with "library ... not found".
 */
class BundledLibrariesTest {

    /** Tests run in the module folder; the archives come from packages/build-android-libs.sh. */
    private val bundled = File("../../app/bundled-packages")

    private val packages: List<PackageInfo> by lazy {
        Json { ignoreUnknownKeys = true }
            .decodeFromString(PackageIndex.serializer(), File(bundled, "index.json").readText())
            .packages
    }

    /** The files of one package archive: path inside the archive to its bytes (libraries only). */
    private fun libraries(pkg: PackageInfo): Map<String, ByteArray> {
        val archive = File(bundled, pkg.downloadUrl.removePrefix("asset:packages/"))
        assertTrue(archive.isFile, "${pkg.name} (${pkg.architecture}): ${archive.path} is missing")
        val files = LinkedHashMap<String, ByteArray>()
        TarArchiveInputStream(XZCompressorInputStream(archive.inputStream().buffered())).use { tar ->
            while (true) {
                val entry = tar.nextEntry ?: break
                val name = entry.name.removePrefix("./")
                if (entry.isFile && LIBRARY.matches(name.substringAfterLast('/'))) files[name] = tar.readBytes()
            }
        }
        return files
    }

    @Test
    fun `every bundled library links and loads in an exported app`() {
        assertTrue(packages.isNotEmpty())
        val problems = mutableListOf<String>()
        for ((arch, archPackages) in packages.groupBy { it.architecture }) {
            val byName = archPackages.associateBy { it.name }
            val contents = archPackages.associate { it.name to libraries(it) }
            // Every package's shared libraries, by file name and soname: what an export may bundle.
            val bundledSonames = archPackages.flatMap { pkg ->
                pkg.build.runtimeLibraries.flatMap { path ->
                    val info = contents.getValue(pkg.name)[path]?.let(ElfDynamicInfo::parse)
                    listOfNotNull(path.substringAfterLast('/'), info?.soname)
                }
            }.toSet()

            for (pkg in archPackages) {
                val where = "${pkg.name} ($arch)"
                val files = contents.getValue(pkg.name)
                fun inLibDirs(file: String) = pkg.build.libDirs.any { dir -> "${dir.trimEnd('/')}/$file" in files }

                // -lname must name a file of the package, or a library of Android itself.
                for (name in pkg.build.linkLibraries) {
                    if (!inLibDirs("lib$name.so") && !inLibDirs("lib$name.a") && name !in AndroidSystemLibraries.LINK_NAMES) {
                        problems += "$where: -l$name is neither in the package nor a system library"
                    }
                }
                // A shared library linked by name must be bundled, or the app cannot load it.
                for (name in pkg.build.linkLibraries) {
                    val shared = pkg.build.libDirs.map { "${it.trimEnd('/')}/lib$name.so" }.firstOrNull { it in files } ?: continue
                    if (shared !in pkg.build.runtimeLibraries && name !in AndroidSystemLibraries.LINK_NAMES) {
                        problems += "$where: lib$name.so is linked but not a runtime library"
                    }
                }
                for (path in pkg.build.runtimeLibraries) {
                    val bytes = files[path] ?: run { problems += "$where: runtime library $path is missing"; null } ?: continue
                    val info = ElfDynamicInfo.parse(bytes) ?: run { problems += "$where: $path is not an ELF file"; null } ?: continue
                    // The program records the soname; the app holds the file name. They must agree.
                    if (info.soname != path.substringAfterLast('/')) problems += "$where: $path has soname ${info.soname}"
                    // Dependencies must come from the package, its dependencies, libc++ or Android.
                    val allowed = bundledSonames + AndroidSystemLibraries.FILE_NAMES + CXX_SHARED
                    info.needed.filterNot { it in allowed }.forEach { problems += "$where: $path needs $it, which no export contains" }
                    // ... and from a package this one depends on, so the build declares it.
                    val reachable = dependencyClosure(pkg, byName).flatMap { dep ->
                        dep.build.runtimeLibraries.map { it.substringAfterLast('/') }
                    }.toSet() + AndroidSystemLibraries.FILE_NAMES + CXX_SHARED
                    info.needed.filter { it in bundledSonames && it !in reachable }
                        .forEach { problems += "$where: $path needs $it from a package it does not depend on" }
                }
            }
        }
        if (problems.isNotEmpty()) fail(problems.joinToString("\n"))
    }

    @Test
    fun `no bundled shared library shares a name with a toolchain library`() {
        // Termux's copies come first on clang's search path; package libraries are linked by
        // path, but a shared library is also found by name when another one needs it.
        val termux = setOf("libncursesw.so", "libformw.so", "libmenuw.so", "libpanelw.so", "libz.so", "liblzma.so", "libc++.so")
        val clashes = packages.flatMap { it.build.runtimeLibraries }.map { it.substringAfterLast('/') }.filter { it in termux }
        assertTrue(clashes.isEmpty(), "bundled shared libraries named like Termux's: $clashes")
    }

    private fun dependencyClosure(pkg: PackageInfo, byName: Map<String, PackageInfo>): Set<PackageInfo> {
        val seen = LinkedHashSet<PackageInfo>()
        fun visit(p: PackageInfo) {
            if (!seen.add(p)) return
            p.depends.flatMap { it.split('|') }.map(DependencyResolver::packageName).mapNotNull(byName::get).forEach(::visit)
        }
        visit(pkg)
        return seen
    }

    private companion object {
        val LIBRARY = Regex("lib.+\\.(so|a)")
        const val CXX_SHARED = "libc++_shared.so"
    }
}
