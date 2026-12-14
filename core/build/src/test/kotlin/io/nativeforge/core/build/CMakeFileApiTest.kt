package io.nativeforge.core.build

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.system.CMakeFileApi
import io.nativeforge.core.build.system.CMakeProgram
import java.io.File
import java.nio.file.Files
import java.util.concurrent.TimeUnit
import org.junit.Assume.assumeTrue
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue

class CMakeFileApiTest {

    private val buildDir: File = Files.createTempDirectory("nf-fileapi").toFile()
    private val reply = File(buildDir, ".cmake/api/v1/reply")

    /** A reply shaped like the one CMake 3.28 writes for a client query (trimmed to the fields read). */
    private fun writeReply(index: String = "index-2026-12-14T02-37-01-0155.json", targets: List<Pair<String, String>>) {
        reply.mkdirs()
        File(reply, index).writeText(
            """{"cmake":{"version":{"string":"3.28.3"}},"objects":[],
              "reply":{"client-nativeforge":{"codemodel-v2":{"jsonFile":"codemodel-v2-1.json","kind":"codemodel","version":{"major":2,"minor":6}}}}}""",
        )
        val entries = targets.joinToString(",") { (name, _) ->
            """{"directoryIndex":0,"id":"$name::@1","jsonFile":"target-$name.json","name":"$name","projectIndex":0}"""
        }
        File(reply, "codemodel-v2-1.json").writeText(
            """{"kind":"codemodel","paths":{"build":"${buildDir.path}","source":"/src"},
              "configurations":[{"name":"Debug","directories":[],"projects":[],"targets":[$entries]}],
              "version":{"major":2,"minor":6}}""",
        )
        targets.forEach { (name, json) -> File(reply, "target-$name.json").writeText(json) }
    }

    private fun target(name: String, type: String, path: String?) =
        name to """{"name":"$name","type":"$type","paths":{"build":".","source":"."}""" +
            (path?.let { ""","nameOnDisk":"${File(it).name}","artifacts":[{"path":"$it"}]""" } ?: "") + "}"

    @Test
    fun `the query asks for the code model as the nativeforge client`() {
        CMakeFileApi.writeQuery(buildDir)
        assertTrue(File(buildDir, ".cmake/api/v1/query/client-nativeforge/codemodel-v2").isFile)
    }

    @Test
    fun `no reply means the targets are unknown`() {
        assertNull(CMakeFileApi.programs(buildDir))
    }

    @Test
    fun `programs are executables and shared libraries with their real output files`() {
        writeReply(
            targets = listOf(
                target("app", "EXECUTABLE", "app/demo-cli"),
                target("core", "STATIC_LIBRARY", "libcore.a"),
                target("plug", "SHARED_LIBRARY", "libplug.so"),
                target("docs", "UTILITY", null),
                target("tool", "EXECUTABLE", "/opt/out/tool"),
            ),
        )

        val programs = CMakeFileApi.programs(buildDir)!!

        assertEquals(
            listOf(
                CMakeProgram("app", ArtifactKind.EXECUTABLE, File(buildDir, "app/demo-cli"), isTest = false),
                CMakeProgram("plug", ArtifactKind.SHARED_LIBRARY, File(buildDir, "libplug.so"), isTest = false),
                CMakeProgram("tool", ArtifactKind.EXECUTABLE, File("/opt/out/tool"), isTest = false),
            ),
            programs,
        )
    }

    @Test
    fun `a program that a CTest file runs is a test`() {
        writeReply(targets = listOf(target("app", "EXECUTABLE", "app/app"), target("checks", "EXECUTABLE", "tests/checks")))
        File(buildDir, "tests").mkdirs()
        File(buildDir, "CTestTestfile.cmake").writeText("subdirs(\"tests\")\n")
        File(buildDir, "tests/CTestTestfile.cmake").writeText(
            "# CMake generated Testfile\nadd_test([=[core]=] \"${buildDir.path}/tests/checks\" \"--fast\")\n" +
                "set_tests_properties([=[core]=] PROPERTIES  _BACKTRACE_TRIPLES \"x\")\n",
        )

        val programs = CMakeFileApi.programs(buildDir)!!.associateBy { it.name }

        assertTrue(programs.getValue("checks").isTest)
        assertFalse(programs.getValue("app").isTest)
    }

    @Test
    fun `test-like names count as tests`() {
        listOf("core_tests", "test_core", "unit-test", "tests", "CoreTests", "parser_test").forEach {
            assertTrue(CMakeFileApi.looksLikeTest(it), it)
        }
        listOf("latest", "app", "contest", "attestation", "main").forEach {
            assertFalse(CMakeFileApi.looksLikeTest(it), it)
        }
    }

    @Test
    fun `only the newest index file is read`() {
        writeReply(index = "index-2026-01-01T00-00-00-0000.json", targets = listOf(target("old", "EXECUTABLE", "old")))
        // A later configure: its own code model and the index pointing to it.
        File(reply, "index-2026-12-14T02-37-01-0155.json").writeText(
            """{"reply":{"client-nativeforge":{"codemodel-v2":{"jsonFile":"codemodel-v2-2.json"}}}}""",
        )
        File(reply, "codemodel-v2-2.json").writeText(
            """{"configurations":[{"targets":[{"name":"new","jsonFile":"target-new.json"}]}]}""",
        )
        File(reply, "target-new.json").writeText("""{"name":"new","type":"EXECUTABLE","artifacts":[{"path":"bin/new"}]}""")

        assertEquals(listOf("new"), CMakeFileApi.programs(buildDir)!!.map { it.name })
    }

    @Test
    fun `a damaged reply means the targets are unknown`() {
        reply.mkdirs()
        File(reply, "index-1.json").writeText("{not json")
        assertNull(CMakeFileApi.programs(buildDir))
    }

    @Test
    fun `reads the reply of a real cmake configure`() {
        val cmake = System.getenv("PATH").orEmpty().split(File.pathSeparator).map { File(it, "cmake") }.firstOrNull { it.canExecute() }
        assumeTrue("cmake is not installed", cmake != null)
        val source = Files.createTempDirectory("nf-fileapi-src").toFile()
        mapOf(
            "CMakeLists.txt" to "cmake_minimum_required(VERSION 3.14)\nproject(demo C)\nenable_testing()\nadd_subdirectory(app)\nadd_subdirectory(tests)\n",
            "app/CMakeLists.txt" to "add_executable(app main.c)\nset_target_properties(app PROPERTIES OUTPUT_NAME demo-cli)\n",
            "app/main.c" to "int main(void) { return 0; }\n",
            "tests/CMakeLists.txt" to "add_executable(checks t.c)\nadd_test(NAME core COMMAND checks)\n",
            "tests/t.c" to "int main(void) { return 0; }\n",
        ).forEach { (path, text) -> File(source, path).apply { parentFile.mkdirs(); writeText(text) } }
        CMakeFileApi.writeQuery(buildDir)

        val process = ProcessBuilder(cmake!!.path, "-S", source.path, "-B", buildDir.path).redirectErrorStream(true).start()
        val log = process.inputStream.bufferedReader().readText()
        assumeTrue("cmake could not configure: $log", process.waitFor(2, TimeUnit.MINUTES) && process.exitValue() == 0)

        val programs = CMakeFileApi.programs(buildDir)!!.associateBy { it.name }
        assertEquals(File(buildDir, "app/demo-cli"), programs.getValue("app").file)
        assertFalse(programs.getValue("app").isTest)
        assertTrue(programs.getValue("checks").isTest)
    }
}
