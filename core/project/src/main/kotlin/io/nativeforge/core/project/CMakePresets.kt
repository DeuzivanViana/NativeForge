package io.nativeforge.core.project

import io.nativeforge.core.project.model.ProjectConfig
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.contentOrNull
import java.io.File

/** A configure preset the user can pick, with what it inherits already applied. */
data class CMakePreset(
    val name: String,
    val displayName: String,
    val description: String,
    /** `generator` as written in the file ("Ninja", "Unix Makefiles"...), or null. */
    val generator: String?,
    /** CMAKE_BUILD_TYPE the preset sets, or null. */
    val buildType: String?,
    /** Names of the cache variables the preset sets (not the ones it unsets with `null`). */
    val variables: Set<String>,
    /** It brings its own toolchain file (vcpkg, a cross compiler), rarely one that exists on the phone. */
    val hasToolchainFile: Boolean,
)

/**
 * The configure presets of a CMake project: `CMakePresets.json`, `CMakeUserPresets.json` and
 * the files they include.
 *
 * CMake itself applies the preset (`cmake --preset`). This reader only answers what the IDE
 * needs before that: which presets to offer, their build type and which variables they set.
 * It is lenient on purpose: a file it cannot read, an include with a macro it does not know or
 * a condition it cannot decide is left for CMake to report.
 */
class CMakePresets private constructor(
    /** Presets that can be configured on this system: neither hidden nor disabled by their condition. */
    val configurePresets: List<CMakePreset>,
    /** Configure presets that a (visible) test preset uses, in file order. */
    private val tested: List<String>,
) {
    fun find(name: String): CMakePreset? = configurePresets.firstOrNull { it.name == name }

    /**
     * The preset for debug builds: the first one of build type Debug, else the first that is not
     * optimized, else the first. Null when there are none.
     */
    fun defaultDebug(): CMakePreset? =
        preferred.firstOrNull { it.buildType.equals("Debug", ignoreCase = true) }
            ?: preferred.firstOrNull { !it.isOptimized }
            ?: preferred.firstOrNull()

    /** The preset for release builds, or null when no preset is an optimized build. */
    fun defaultRelease(): CMakePreset? =
        preferred.firstOrNull { it.buildType.equals("Release", ignoreCase = true) } ?: preferred.firstOrNull { it.isOptimized }

    /**
     * The preset whose build has the tests, when [selected] is used to run the program:
     * [selected] when a test preset uses it or the project has no test presets, else the first
     * test preset's.
     */
    fun forTests(selected: String): String =
        if (selected in tested) selected else tested.firstOrNull { find(it) != null } ?: selected

    /**
     * Presets with their own toolchain file are never a default: it is rarely on the phone, and
     * the project may well build without a preset. The user can still pick one.
     */
    private val preferred get() = configurePresets.filterNot { it.hasToolchainFile }

    private val CMakePreset.isOptimized get() = buildType?.lowercase() in OPTIMIZED

    companion object {
        const val FILE_NAME = "CMakePresets.json"
        const val USER_FILE_NAME = "CMakeUserPresets.json"

        private const val MAX_BYTES = 1024 * 1024L
        private const val MAX_FILES = 64
        private val OPTIMIZED = setOf("release", "relwithdebinfo", "minsizerel")
        /** `\}` stays escaped: Android's engine refuses a bare `}`, which the JVM of the tests accepts. */
        private val MACRO = Regex("""\$(env|penv)?\{([^}]*)\}""")

        /** Keys a preset does not take from the ones it inherits. */
        private val NOT_INHERITED = setOf("name", "hidden", "inherits", "description", "displayName")

        /** Keys whose entries are merged one by one. */
        private val MERGED = setOf("cacheVariables", "environment")

        /** Environment NativeForge configures with, which presets may test in conditions. */
        private val ENVIRONMENT = mapOf("NATIVEFORGE" to "1")

        fun exist(root: File): Boolean = File(root, FILE_NAME).isFile || File(root, USER_FILE_NAME).isFile

        /**
         * Reads the presets of the project in [root]; null when it has no presets file. Blocking I/O.
         * [hostSystemName] is what CMake calls the system it runs on: Termux's CMake says
         * "Android", so presets limited to Linux are disabled on the phone.
         */
        fun read(root: File, hostSystemName: String = "Android"): CMakePresets? {
            if (!exist(root)) return null
            val files = mutableListOf<JsonObject>()
            val visited = mutableSetOf<File>()
            // The user's file includes the project's implicitly.
            listOf(FILE_NAME, USER_FILE_NAME).forEach { load(File(root, it), root, visited, files) }
            val configure = byName(files, "configurePresets")
            val visible = configure.values
                .filterNot { it.flag("hidden") }
                .map { it.text("name")!! to resolve(it, configure) }
                .filter { (name, preset) -> preset["condition"]?.let { evaluate(it, macros(root, hostSystemName, name, preset)) } != false }
                .map { (name, preset) -> toPreset(name, preset, macros(root, hostSystemName, name, preset)) }
            val tests = byName(files, "testPresets")
            val tested = tests.values.filterNot { it.flag("hidden") }.mapNotNull { resolve(it, tests).text("configurePreset") }
            return CMakePresets(visible, tested.distinct())
        }

        /** Adds [file]'s includes, then [file], to [into]. */
        private fun load(file: File, root: File, visited: MutableSet<File>, into: MutableList<JsonObject>) {
            val key = runCatching { file.canonicalFile }.getOrDefault(file)
            if (visited.size >= MAX_FILES || !key.isFile || key.length() > MAX_BYTES || !visited.add(key)) return
            val json = runCatching { ProjectJson.parseToJsonElement(file.readText()) as? JsonObject }.getOrNull() ?: return
            (json["include"] as? JsonArray).orEmpty().forEach { entry ->
                val path = (entry as? JsonPrimitive)?.contentOrNull
                    ?.let { expand(it, mapOf("sourceDir" to root.path, "fileDir" to file.parent.orEmpty())) } ?: return@forEach
                load(File(path).takeIf { it.isAbsolute } ?: File(file.parentFile, path), root, visited, into)
            }
            into += json
        }

        private fun byName(files: List<JsonObject>, kind: String): Map<String, JsonObject> =
            files.flatMap { (it[kind] as? JsonArray).orEmpty() }.filterIsInstance<JsonObject>()
                .filter { !it.text("name").isNullOrEmpty() }
                .associateByTo(LinkedHashMap()) { it.text("name")!! }

        /** [preset] with the fields it inherits; the first of several parents wins, as in CMake. */
        private fun resolve(preset: JsonObject, all: Map<String, JsonObject>, path: Set<String> = emptySet()): JsonObject {
            val name = preset.text("name").orEmpty()
            if (name in path) return preset
            val parents = when (val inherits = preset["inherits"]) {
                is JsonArray -> inherits.mapNotNull { (it as? JsonPrimitive)?.contentOrNull }
                is JsonPrimitive -> listOfNotNull(inherits.contentOrNull)
                else -> emptyList()
            }
            val result = LinkedHashMap<String, JsonElement>(preset)
            parents.mapNotNull(all::get).forEach { parent ->
                resolve(parent, all, path + name).forEach { (key, value) ->
                    val own = result[key]
                    when {
                        key in NOT_INHERITED -> Unit
                        own == null -> result[key] = value
                        key in MERGED && own is JsonObject && value is JsonObject -> result[key] = JsonObject(value + own)
                    }
                }
            }
            return JsonObject(result)
        }

        private fun toPreset(name: String, preset: JsonObject, macros: Map<String, String>): CMakePreset {
            val variables = (preset["cacheVariables"] as? JsonObject).orEmpty().filterValues { it !is JsonNull }
            val buildType = variables["CMAKE_BUILD_TYPE"].let { (it as? JsonObject)?.get("value") ?: it }
            return CMakePreset(
                name = name,
                displayName = preset.text("displayName")?.takeIf(String::isNotBlank) ?: name,
                description = preset.text("description").orEmpty(),
                generator = preset.text("generator")?.let { expand(it, macros) },
                buildType = (buildType as? JsonPrimitive)?.contentOrNull?.let { expand(it, macros) }?.takeIf(String::isNotBlank),
                variables = variables.keys,
                hasToolchainFile = !preset.text("toolchainFile").isNullOrBlank() || "CMAKE_TOOLCHAIN_FILE" in variables,
            )
        }

        private fun macros(root: File, hostSystemName: String, name: String, preset: JsonObject): Map<String, String> = mapOf(
            "sourceDir" to root.path,
            "sourceParentDir" to root.parent.orEmpty(),
            "sourceDirName" to root.name,
            "presetName" to name,
            "generator" to preset.text("generator").orEmpty(),
            "hostSystemName" to hostSystemName,
            "dollar" to "$",
        )

        /** [text] with its macros replaced, or null when one is not known here. */
        private fun expand(text: String, macros: Map<String, String>): String? {
            var known = true
            val expanded = MACRO.replace(text) { match ->
                val (scope, name) = match.destructured
                val value = if (scope.isEmpty()) macros[name] else ENVIRONMENT[name]
                if (value == null) known = false
                value.orEmpty()
            }
            return expanded.takeIf { known }
        }

        /** The value of a preset condition, or null when it cannot be decided here. */
        private fun evaluate(condition: JsonElement, macros: Map<String, String>): Boolean? {
            if (condition is JsonNull) return true
            if (condition is JsonPrimitive) return condition.booleanOrNull
            if (condition !is JsonObject) return null
            fun value(key: String) = condition.text(key)?.let { expand(it, macros) }
            fun conditions() = (condition["conditions"] as? JsonArray).orEmpty().map { evaluate(it, macros) }
            return when (condition.text("type")) {
                "const" -> (condition["value"] as? JsonPrimitive)?.booleanOrNull
                "equals" -> both(value("lhs"), value("rhs")) { a, b -> a == b }
                "notEquals" -> both(value("lhs"), value("rhs")) { a, b -> a != b }
                "inList", "notInList" -> {
                    val list = (condition["list"] as? JsonArray).orEmpty().map { (it as? JsonPrimitive)?.contentOrNull?.let { v -> expand(v, macros) } }
                    both(value("string"), list.takeIf { null !in it }) { string, items -> (string in items) == (condition.text("type") == "inList") }
                }
                "matches", "notMatches" -> both(value("string"), value("regex")) { string, regex ->
                    runCatching { Regex(regex).containsMatchIn(string) }.getOrNull()?.let { it == (condition.text("type") == "matches") }
                }
                "anyOf" -> conditions().let { if (true in it) true else if (null in it) null else false }
                "allOf" -> conditions().let { if (false in it) false else if (null in it) null else true }
                "not" -> condition["condition"]?.let { evaluate(it, macros) }?.not()
                else -> null
            }
        }

        private fun <A : Any, B : Any> both(a: A?, b: B?, compare: (A, B) -> Boolean?): Boolean? =
            if (a == null || b == null) null else compare(a, b)

        private fun JsonObject.text(key: String): String? = (get(key) as? JsonPrimitive)?.takeIf { it.isString }?.contentOrNull

        private fun JsonObject.flag(key: String): Boolean = (get(key) as? JsonPrimitive)?.booleanOrNull == true
    }
}

/** This configuration with the default presets of the project in [root], or unchanged when it has none. */
internal fun ProjectConfig.withDefaultPresets(root: File): ProjectConfig {
    val presets = CMakePresets.read(root) ?: return this
    val debug = presets.defaultDebug() ?: return this
    return copy(cmakePreset = debug.name, cmakeReleasePreset = presets.defaultRelease()?.name?.takeIf { it != debug.name }.orEmpty())
}
