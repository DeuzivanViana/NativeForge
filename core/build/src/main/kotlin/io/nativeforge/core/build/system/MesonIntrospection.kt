package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.ArtifactKind
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.io.File

/**
 * Reads the targets of a configured Meson build from the introspection files every
 * `meson setup` writes (`meson-info/intro-targets.json` and `intro-tests.json`), so the program
 * of a target in a subfolder or with another output name runs, as [CMakeFileApi] does for CMake.
 */
object MesonIntrospection {

    private val json = Json { ignoreUnknownKeys = true }

    /**
     * The executables and shared libraries of the last setup of [buildDir], in Meson's order,
     * or null when the folder was never set up (or the files cannot be read).
     */
    fun programs(buildDir: File): List<CMakeProgram>? = runCatching {
        val info = File(buildDir, "meson-info")
        val targets = File(info, "intro-targets.json").takeIf { it.isFile } ?: return null
        val tests = testPrograms(File(info, "intro-tests.json"))
        (json.parseToJsonElement(targets.readText()) as JsonArray).mapNotNull { element ->
            val target = element as? JsonObject ?: return@mapNotNull null
            val kind = when (target.string("type")) {
                "executable" -> ArtifactKind.EXECUTABLE
                "shared library", "shared module" -> ArtifactKind.SHARED_LIBRARY
                else -> return@mapNotNull null
            }
            val name = target.string("name") ?: return@mapNotNull null
            val path = (target["filename"] as? JsonArray)?.firstOrNull()?.jsonPrimitive?.content ?: return@mapNotNull null
            val file = File(path).let { if (it.isAbsolute) it else File(buildDir, path) }
            CMakeProgram(name, kind, file, isTest = file.absoluteFile.normalize() in tests || CMakeFileApi.looksLikeTest(name))
        }
    }.getOrNull()

    /** The programs `meson test` runs (the first word of each test's command). */
    private fun testPrograms(file: File): Set<File> = runCatching {
        if (!file.isFile) return emptySet()
        (json.parseToJsonElement(file.readText()) as JsonArray).mapNotNull { test ->
            (test.jsonObject["cmd"] as? JsonArray)?.firstOrNull()?.jsonPrimitive?.content?.let { File(it).absoluteFile.normalize() }
        }.toSet()
    }.getOrDefault(emptySet())

    private fun JsonObject.string(key: String): String? = runCatching { this[key]?.jsonPrimitive?.content }.getOrNull()
}
