package io.nativeforge.core.build

import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import org.junit.Rule
import org.junit.rules.TemporaryFolder
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class BuildCleanerTest {

    @get:Rule
    val temp = TemporaryFolder()

    private fun project(buildRoot: File? = null) =
        Project(temp.newFolder("demo"), ProjectConfig(name = "demo"), buildRoot = buildRoot)

    private fun File.put(path: String, text: String = "x") = File(this, path).apply { parentFile.mkdirs(); writeText(text) }

    @Test
    fun `removes build outputs and keeps code intelligence and sources`() {
        val project = project()
        val build = project.buildDirectory
        build.put("debug/main.o")
        build.put("release-makefiles/CMakeCache.txt")
        build.put("web/index.html")
        val index = build.put(".nativeforge/.cache/clangd/index/main.c.idx")
        val source = project.root.put("src/main.c", "int main(void) { return 0; }")

        assertEquals(BuildCleaner.Result(removed = 3, failed = emptyList()), BuildCleaner.clean(project))

        assertEquals(listOf(".nativeforge"), build.list()!!.toList())
        assertTrue(index.isFile)
        assertTrue(source.isFile)
    }

    @Test
    fun `an external project cleans its private build folder`() {
        val buildRoot = temp.newFolder("private-build")
        val project = project(buildRoot)
        buildRoot.put("debug/main")
        assertEquals(1, BuildCleaner.clean(project).removed)
        assertFalse(File(buildRoot, "debug").exists())
    }

    @Test
    fun `nothing to clean is not an error`() {
        assertEquals(BuildCleaner.Result(removed = 0, failed = emptyList()), BuildCleaner.clean(project()))
    }

    @Test
    fun `links are removed without touching what they point to`() {
        val project = project()
        val outside = temp.newFolder("outside").apply { put("keep.txt") }
        project.buildDirectory.mkdirs()
        Files.createSymbolicLink(File(project.buildDirectory, "debug").toPath(), outside.toPath())
        assertEquals(1, BuildCleaner.clean(project).removed)
        assertTrue(File(outside, "keep.txt").isFile)
    }

    @Test
    fun `a build folder that is itself a link is left alone`() {
        val project = project()
        val outside = temp.newFolder("elsewhere").apply { put("debug/important.c") }
        Files.createSymbolicLink(project.buildDirectory.toPath(), outside.toPath())
        val result = BuildCleaner.clean(project)
        assertEquals(0, result.removed)
        assertEquals(listOf(project.buildDirectory.path), result.failed)
        assertTrue(File(outside, "debug/important.c").isFile)
    }
}
