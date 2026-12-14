package io.nativeforge.core.build

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.ArtifactResolution
import io.nativeforge.core.build.system.CMakeProgram
import io.nativeforge.core.build.system.CMakeRunTarget
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

class CMakeRunTargetTest {

    private val dir: File = Files.createTempDirectory("nf-run-target").toFile()

    private fun program(name: String, kind: ArtifactKind = ArtifactKind.EXECUTABLE, test: Boolean = false, modified: Long = 1_000) =
        CMakeProgram(name, kind, File(dir, "out/$name").apply { parentFile.mkdirs(); writeText(""); setLastModified(modified) }, test)

    private val app = program("app")
    private val tests = program("app_tests", test = true, modified = 5_000)
    private val plugin = program("plug", ArtifactKind.SHARED_LIBRARY)

    @Test
    fun `a named target runs its own output file`() {
        val found = assertIs<ArtifactResolution.Found>(CMakeRunTarget.resolve(listOf(app, tests), "app_tests", ArtifactKind.EXECUTABLE))
        assertEquals(tests.file, found.file)
    }

    @Test
    fun `a named target that does not exist fails and lists the programs`() {
        val failed = assertIs<ArtifactResolution.Failed>(CMakeRunTarget.resolve(listOf(app, tests), "server", ArtifactKind.EXECUTABLE))
        assertTrue("'server'" in failed.message, failed.message)
        assertTrue("app, app_tests (test)" in failed.message, failed.message)
    }

    @Test
    fun `a named target of the wrong kind fails instead of running`() {
        val failed = assertIs<ArtifactResolution.Failed>(CMakeRunTarget.resolve(listOf(app, plugin), "app", ArtifactKind.SHARED_LIBRARY))
        assertTrue("shared library" in failed.message, failed.message)
    }

    @Test
    fun `without a name the only program of the right kind runs`() {
        val found = assertIs<ArtifactResolution.Found>(CMakeRunTarget.resolve(listOf(app, plugin), "", ArtifactKind.SHARED_LIBRARY))
        assertEquals(plugin.file, found.file)
        assertNull(found.note)
    }

    @Test
    fun `without a name the program that is not a test runs, and the others are named`() {
        // The tests were linked last: before, the newest program ran.
        val found = assertIs<ArtifactResolution.Found>(CMakeRunTarget.resolve(listOf(app, tests), "", ArtifactKind.EXECUTABLE))
        assertEquals(app.file, found.file)
        assertTrue(found.note!!.contains("app, app_tests (test)"), found.note)
    }

    @Test
    fun `without a name and several programs the newest runs`() {
        val older = program("cli", modified = 1_000)
        val newer = program("server", modified = 9_000)
        val found = assertIs<ArtifactResolution.Found>(CMakeRunTarget.resolve(listOf(older, newer), "", ArtifactKind.EXECUTABLE))
        assertEquals(newer.file, found.file)
    }

    @Test
    fun `unknown targets keep the old search`() {
        assertIs<ArtifactResolution.Unknown>(CMakeRunTarget.resolve(null, "app", ArtifactKind.EXECUTABLE))
        assertIs<ArtifactResolution.Unknown>(CMakeRunTarget.resolve(listOf(plugin), "", ArtifactKind.EXECUTABLE))
    }
}
