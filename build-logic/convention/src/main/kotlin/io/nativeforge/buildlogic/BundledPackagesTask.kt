package io.nativeforge.buildlogic

import groovy.json.JsonOutput
import groovy.json.JsonSlurper
import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.CacheableTask
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.InputDirectory
import org.gradle.api.tasks.OutputDirectory
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction

/**
 * Writes the bundled packages of one architecture as an assets directory:
 * `packages/index.json` with only the entries for [architecture] and `all`, plus the
 * `packages/<architecture>/` and `packages/all/` archives they name.
 *
 * The source is the whole set built by `packages/build-android-libs.sh` (every
 * architecture and one index); each APK flavor carries only its own part.
 */
@CacheableTask
abstract class BundledPackagesTask : DefaultTask() {
    /** `app/bundled-packages/`: `index.json` and one directory per architecture. */
    @get:InputDirectory
    @get:PathSensitive(PathSensitivity.RELATIVE)
    abstract val packagesDirectory: DirectoryProperty

    /** Architecture directory to keep, such as `aarch64` (see [IdeAbi.packagesArch]). */
    @get:Input
    abstract val architecture: Property<String>

    @get:OutputDirectory
    abstract val outputDirectory: DirectoryProperty

    @TaskAction
    fun generate() {
        val source = packagesDirectory.get().asFile
        val target = outputDirectory.get().asFile.resolve("packages").apply { deleteRecursively(); mkdirs() }
        val kept = setOf(architecture.get(), ARCH_INDEPENDENT)

        @Suppress("UNCHECKED_CAST")
        val index = JsonSlurper().parse(source.resolve("index.json")) as Map<String, Any?>
        @Suppress("UNCHECKED_CAST")
        val packages = (index["packages"] as List<Map<String, Any?>>).filter { it["architecture"] in kept }
        if (packages.none { it["architecture"] == architecture.get() }) {
            throw GradleException("${source.resolve("index.json")} has no packages for ${architecture.get()}")
        }
        packages.forEach { pkg ->
            val url = pkg["downloadUrl"] as? String ?: return@forEach
            if (!url.startsWith(ASSET_PREFIX)) return@forEach
            val path = url.removePrefix(ASSET_PREFIX)
            if (path.substringBefore('/') !in kept || !source.resolve(path).isFile) {
                throw GradleException("Package ${pkg["name"]} (${pkg["architecture"]}) names $url, which is not in $source")
            }
        }
        target.resolve("index.json").writeText(JsonOutput.prettyPrint(JsonOutput.toJson(index + ("packages" to packages))) + "\n")
        kept.map(source::resolve).filter { it.isDirectory }.forEach { it.copyRecursively(target.resolve(it.name)) }
    }

    private companion object {
        const val ARCH_INDEPENDENT = "all"
        const val ASSET_PREFIX = "asset:packages/"
    }
}
