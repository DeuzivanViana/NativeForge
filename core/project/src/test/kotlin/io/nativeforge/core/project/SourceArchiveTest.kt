package io.nativeforge.core.project

import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.file.Files
import java.util.zip.ZipInputStream
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** "Export code (.zip)" packs what the user wrote and leaves build output and caches out. */
class SourceArchiveTest {
    private val root: File = Files.createTempDirectory("nf-archive").toFile()

    private fun file(path: String, text: String = path) = File(root, path).apply { parentFile.mkdirs(); writeText(text) }

    private fun bytes(path: String, content: ByteArray) = File(root, path).apply { parentFile.mkdirs(); writeBytes(content) }

    private fun unzip(bytes: ByteArray): Map<String, String> {
        val result = linkedMapOf<String, String>()
        ZipInputStream(ByteArrayInputStream(bytes)).use { zip ->
            while (true) {
                val entry = zip.nextEntry ?: break
                result[entry.name] = if (entry.isDirectory) "" else zip.readBytes().decodeToString()
            }
        }
        return result
    }

    @Test
    fun `sources, scripts, assets and dotfiles are packed under the project's folder`() {
        file("nativeforge.json", "{}")
        file("src/main.c", "int main(void) { return 0; }")
        file("include/app.h")
        file("CMakeLists.txt")
        file("assets/level.txt")
        file(".gitignore", "build/")
        file("third_party/lib/build/rules.cmake")

        val out = ByteArrayOutputStream()
        val summary = SourceArchive.write(Project(root, ProjectConfig(name = "Hello")), out)
        val entries = unzip(out.toByteArray())

        assertEquals(
            listOf(
                "Hello/", "Hello/.gitignore", "Hello/CMakeLists.txt", "Hello/assets/level.txt", "Hello/include/app.h",
                "Hello/nativeforge.json", "Hello/src/main.c", "Hello/third_party/lib/build/rules.cmake",
            ),
            entries.keys.toList(),
        )
        assertEquals("int main(void) { return 0; }", entries["Hello/src/main.c"])
        assertEquals(7, summary.files)
    }

    @Test
    fun `prebuilt libraries stay only when asked for`() {
        file("src/main.c")
        bytes("lib/libown.a", "!<arch>\n".toByteArray())
        bytes("lib/own.o", byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte()))

        assertEquals(listOf("src/main.c"), SourceArchive.entries(root).map { it.first })
        assertEquals(listOf("lib/libown.a", "src/main.c"), SourceArchive.entries(root, prebuiltLibraries = true).map { it.first })
    }

    @Test
    fun `build output, caches, git data and compiled binaries are left out`() {
        file("main.c")
        file("build/debug/main.o")
        file("out/app")
        file(".git/HEAD")
        file(".cache/clangd/index/x")
        file("sub/CMakeFiles/foo.make")
        file("sub/.nativeforge/compile_commands.json")
        file("CMakeCache.txt")
        bytes("main.o", byteArrayOf(0x7F, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), 2, 1, 1, 0))
        bytes("libfoo.a", "!<arch>\nfoo.o/".toByteArray())

        assertEquals(listOf("main.c"), SourceArchive.entries(root).map { it.first })
    }

    @Test
    fun `symbolic links are not followed`() {
        file("main.c")
        val outside = Files.createTempDirectory("nf-archive-outside").toFile()
        File(outside, "secret.txt").writeText("x")
        val linked = runCatching { Files.createSymbolicLink(File(root, "link").toPath(), outside.toPath()) }.isSuccess
        if (!linked) return
        assertEquals(listOf("main.c"), SourceArchive.entries(root).map { it.first })
    }

    @Test
    fun `archive file and folder names are safe`() {
        assertEquals("My Game.zip", SourceArchive.fileName(Project(root, ProjectConfig(name = "My Game"))))
        assertEquals("a_b.zip", SourceArchive.fileName(Project(root, ProjectConfig(name = "a/b"))))
        assertEquals("project.zip", SourceArchive.fileName(Project(root, ProjectConfig(name = ".."))))
        file("x.c")
        val out = ByteArrayOutputStream()
        SourceArchive.write(root, "../evil", out)
        val names = unzip(out.toByteArray()).keys
        assertTrue(names.all { it.startsWith("_evil/") }, names.toString())
        assertFalse(names.any { ".." in it })
    }

    @Test
    fun `backslashes and control characters in file names cannot climb out on Windows`() {
        file("""..\..\evil.bat""", "x")
        file("ok/a\u0007b.c", "y")
        file("a_b", "1")
        file("a\\b", "2")
        val out = ByteArrayOutputStream()
        SourceArchive.write(root, "P", out)
        val names = unzip(out.toByteArray()).keys
        assertTrue(names.none { '\\' in it || it.any { c -> c < ' ' } }, names.toString())
        assertTrue("P/.._.._evil.bat" in names, names.toString())
        assertTrue("P/ok/a_b.c" in names, names.toString())
        // "a\\b" and "a_b" clean to the same name: both stay in the archive.
        assertEquals(2, names.count { it.startsWith("P/a_b") })
    }
}
