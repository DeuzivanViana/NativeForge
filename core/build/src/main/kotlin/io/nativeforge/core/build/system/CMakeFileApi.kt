package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.ArtifactKind
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.io.File
import java.nio.file.Files

/** A program a CMake target builds: an executable or a shared library, at its real output path. */
data class CMakeProgram(
    val name: String,
    val kind: ArtifactKind,
    val file: File,
    /** A CTest test runs this program, or its name looks like a test program's (`core_tests`). */
    val isTest: Boolean,
)

/**
 * Reads the targets of a configured CMake build through CMake's File API (CMake 3.14+).
 *
 * [writeQuery] leaves a query in the build folder before configuring; every configure then
 * writes a reply listing each target, its type and where its output goes. That is the only
 * reliable way to find a program declared in a subfolder (`add_subdirectory(app)`), renamed
 * with `OUTPUT_NAME` or sent elsewhere with `RUNTIME_OUTPUT_DIRECTORY`.
 */
object CMakeFileApi {

    private const val CLIENT = "client-nativeforge"
    private const val CODE_MODEL = "codemodel-v2"
    private const val CTEST_FILE = "CTestTestfile.cmake"
    private const val MAX_CTEST_DEPTH = 8

    private val json = Json { ignoreUnknownKeys = true }

    private fun apiDir(buildDir: File) = File(buildDir, ".cmake/api/v1")

    /** Asks the next configure of [buildDir] for the code model (targets and their outputs). */
    fun writeQuery(buildDir: File) {
        val query = File(apiDir(buildDir), "query/$CLIENT/$CODE_MODEL")
        query.parentFile.mkdirs()
        if (!query.exists()) query.writeText("")
    }

    /**
     * The executables and shared libraries of the last configure of [buildDir], in the order
     * CMake lists them, or null when there is no readable reply (never configured with the
     * query, or a CMake older than 3.14).
     */
    fun programs(buildDir: File): List<CMakeProgram>? = runCatching {
        val reply = File(apiDir(buildDir), "reply")
        // CMake's rule: the index file with the largest name is the current one.
        val index = reply.listFiles { file -> file.name.startsWith("index-") && file.name.endsWith(".json") }
            ?.maxByOrNull { it.name } ?: return null
        val codeModelFile = read(index).obj("reply")?.obj(CLIENT)?.obj(CODE_MODEL)?.string("jsonFile") ?: return null
        val configuration = read(File(reply, codeModelFile)).array("configurations")?.firstOrNull()?.jsonObject ?: return null
        val tests = testCommands(buildDir)
        configuration.array("targets").orEmpty().mapNotNull { entry ->
            val target = read(File(reply, entry.jsonObject.string("jsonFile") ?: return@mapNotNull null))
            val kind = when (target.string("type")) {
                "EXECUTABLE" -> ArtifactKind.EXECUTABLE
                "SHARED_LIBRARY", "MODULE_LIBRARY" -> ArtifactKind.SHARED_LIBRARY
                else -> return@mapNotNull null
            }
            val name = target.string("name") ?: return@mapNotNull null
            val path = target.array("artifacts")?.firstOrNull()?.jsonObject?.string("path") ?: return@mapNotNull null
            val file = File(path).let { if (it.isAbsolute) it else File(buildDir, path) }
            CMakeProgram(name, kind, file, isTest = file.absoluteFile.normalize() in tests || looksLikeTest(name))
        }
    }.getOrNull()

    private val TEST_WORD = Regex("(?i)(^|[_.-])(unit)?tests?($|[_.-])")
    private val CAMEL_TEST = Regex("[a-z0-9]Tests?$|^Tests?[A-Z]")

    /** `core_tests`, `test_core`, `unit-test`, `CoreTests`; not `latest` or `contest`. */
    fun looksLikeTest(name: String): Boolean = TEST_WORD.containsMatchIn(name) || CAMEL_TEST.containsMatchIn(name)

    // add_test(<name> "<program>" ...): <name> is a bracket argument, a quoted one or a plain word.
    private val ADD_TEST = Regex("""add_test\(\s*(?:\[(=*)\[.*?]\1]|"(?:[^"\\]|\\.)*"|[^\s)]+)\s+"((?:[^"\\]|\\.)*)"""")

    /** The programs the build folder's CTest files run, as absolute paths. */
    private fun testCommands(buildDir: File): Set<File> = buildDir.walkTopDown()
        .maxDepth(MAX_CTEST_DEPTH)
        .onEnter { it == buildDir || (it.name != "CMakeFiles" && !it.name.startsWith(".") && !Files.isSymbolicLink(it.toPath())) }
        .filter { it.name == CTEST_FILE && it.isFile }
        .flatMap { file -> ADD_TEST.findAll(file.readText()).map { File(it.groupValues[2]).absoluteFile.normalize() } }
        .toSet()

    private fun read(file: File): JsonObject = json.parseToJsonElement(file.readText()).jsonObject

    private fun JsonObject.obj(key: String): JsonObject? = (this[key] as? JsonObject)
    private fun JsonObject.array(key: String): JsonArray? = (this[key] as? JsonArray)
    private fun JsonObject.string(key: String): String? = (this[key] as? JsonElement)?.let { runCatching { it.jsonPrimitive.content }.getOrNull() }
}
