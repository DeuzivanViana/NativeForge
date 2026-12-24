package io.nativeforge.core.project

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.project.template.TemplateCategory
import io.nativeforge.core.project.template.TemplateSources
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue

class FileSystemProjectRepositoryTest {

    private val workspace: File = Files.createTempDirectory("nf-workspace").toFile()
    private val repository = FileSystemProjectRepository(workspace)

    @Test
    fun `every template creates a project that can be reopened`() = runBlocking<Unit> {
        ProjectTemplates.all.forEachIndexed { index, template ->
            val name = "Project $index"
            val created = repository.create(name, template)
            assertIs<Outcome.Success<*>>(created)

            val reopened = repository.open(name).getOrNull()!!
            assertEquals(name, reopened.config.name)
            assertTrue(reopened.root.walkTopDown().any { it.extension in setOf("c", "cpp") })
            assertTrue(reopened.root.walkTopDown().none { it.readTextOrEmpty().contains("@PROJECT_NAME@") })
        }
        assertEquals(ProjectTemplates.all.size, repository.listProjects().size)
    }

    @Test
    fun `binary files of a template arrive unchanged`() = runBlocking<Unit> {
        val template = ProjectTemplates.all.first { it.id == "raylib-textured-model" }
        val generated = template.generate("helmet")
        assertTrue("assets/flight_helmet.glb" in generated.paths && "src/main.c" in generated.paths)
        val project = repository.create("helmet", template).getOrNull()!!
        val original = generated.assets.getValue("assets/flight_helmet.glb").open().use { it.readBytes() }
        assertEquals("glTF", String(original, 0, 4))
        assertTrue(original.contentEquals(File(project.root, "assets/flight_helmet.glb").readBytes()))
        // The program opens the file by this name.
        assertTrue("\"assets/flight_helmet.glb\"" in File(project.root, "src/main.c").readText())
    }

    @Test
    fun `new projects use the tab width from Settings`() = runBlocking<Unit> {
        var width = 2
        val repository = FileSystemProjectRepository(workspace, tabWidth = { width })
        for (wanted in listOf(2, 4, 8)) {
            width = wanted
            ProjectTemplates.all.forEachIndexed { index, template ->
                val project = repository.create("W$wanted $index", template).getOrNull()!!
                for (file in ProjectIndentation.sourceFiles(project.root)) {
                    val lines = file.readText().lineSequence()
                    if (Indent.usesTabs(lines)) continue
                    assertEquals(wanted, Indent.detectWidth(lines) ?: wanted, "${template.id} ${file.name}")
                }
            }
        }
    }

    @Test
    fun `the tab width changes only the indentation of the sources`() {
        fun content(text: String) = text.lines().map { it.trimStart(' ') }
        for (template in ProjectTemplates.all) for (language in template.languages) for (build in template.buildSystems) {
            val files = template.generate("demo", ProjectOptions(language = language, buildSystem = build)).files
            val converted = ProjectIndentation.apply(files, 2)
            assertEquals(files.keys, converted.keys)
            for ((path, text) in files) {
                assertEquals(content(text), content(converted.getValue(path)), "${template.id} $path")
                if (!ProjectIndentation.isSource(path.substringAfterLast('/'))) assertEquals(text, converted[path])
            }
        }
    }

    @Test
    fun `templates generate sources for every language and build system they offer`() {
        ProjectTemplates.all.forEach { template ->
            template.languages.forEach { language ->
                template.buildSystems.forEach { buildSystem ->
                    val options = ProjectOptions(language = language, buildSystem = buildSystem)
                    val generated = template.generate("demo", options)
                    val extension = if (language == Language.C) ".c" else ".cpp"
                    assertTrue(generated.files.keys.any { it.endsWith(extension) }, "${template.id} $language")
                    assertEquals(language, generated.config.language)
                    assertEquals(buildSystem, generated.config.buildSystem)
                    assertEquals(template.runtime, generated.config.runtime)
                    if (buildSystem == BuildSystemKind.CMAKE) {
                        val cmake = generated.files.getValue("CMakeLists.txt")
                        assertTrue(("CMAKE_" + (if (language == Language.C) "C" else "CXX") + "_STANDARD") in cmake)
                        assertTrue("cmake_minimum_required(VERSION 3.22...4.2)" in cmake, "policies up to CMake 4.2")
                        val target = if (template.runtime.producesSharedLibrary) "add_library(main SHARED" else "add_executable(main"
                        assertTrue(target in cmake, template.id)
                    }
                    if (buildSystem == BuildSystemKind.MAKE) {
                        val makefile = generated.files.getValue("Makefile")
                        assertTrue("\t\$(CC) \$(CFLAGS)" in makefile, "recipes are indented with tabs")
                        assertEquals(TemplateSources.makeArtifact(template.runtime), generated.config.artifactPath)
                    }
                }
            }
        }
    }

    @Test
    fun `template packages are in the bundled index`() {
        // Tests run in the module folder; the index is generated by packages/build-android-libs.sh.
        val index = File("../../app/bundled-packages/index.json").readText()
        val bundled = Regex("\"name\": \"([^\"]+)\"").findAll(index).map { it.groupValues[1] }.toSet()
        assertTrue("sqlite3" in bundled)
        // The bundled index is searched first, so a bundled package named like a Termux package
        // the toolchain or the terminal needs would replace it (bash links Termux's libncursesw.so).
        val termuxBase = setOf("ncurses", "readline", "libandroid-support", "libiconv", "zlib", "openssl", "libc++", "bash")
        assertTrue((bundled intersect termuxBase).isEmpty(), "bundled packages shadow Termux's: ${bundled intersect termuxBase}")
        ProjectTemplates.all.forEach { template ->
            template.requiredPackages.forEach { assertTrue(it in bundled, "${template.id} needs $it") }
        }
    }

    @Test
    fun `sqlite example uses the sqlite3 package in C and C++`() {
        val template = ProjectTemplates.byId("sqlite-todo")!!
        assertEquals(listOf("sqlite3"), template.requiredPackages)
        listOf(Language.C to "src/main.c", Language.CPP to "src/main.cpp").forEach { (language, path) ->
            val generated = template.generate("demo", ProjectOptions(language = language, buildSystem = BuildSystemKind.CMAKE))
            assertTrue("#include <sqlite3.h>" in generated.files.getValue(path), path)
            assertEquals(listOf("sqlite3"), generated.config.packages)
        }
    }

    @Test
    fun `allegro template runs in the SDL2 host in C and C++`() {
        val template = ProjectTemplates.byId("allegro")!!
        assertEquals(RuntimeKind.SDL2, template.runtime)
        assertEquals(listOf("sdl2", "allegro"), template.requiredPackages)
        listOf(Language.C to "src/main.c", Language.CPP to "src/main.cpp").forEach { (language, path) ->
            val generated = template.generate("Bouncy", ProjectOptions(language = language, buildSystem = BuildSystemKind.SINGLE))
            val source = generated.files.getValue(path)
            assertTrue("#include <allegro5/allegro.h>" in source, path)
            assertTrue("#include <allegro5/allegro_primitives.h>" in source, path)
            // The packaged allegro.h turns this main() into SDL_main, which the SDL2 host calls.
            assertTrue(Regex("""int main\(int argc, char ?\*\*? ?\*?argv\)""").containsMatchIn(source), path)
            assertTrue("Hello from Bouncy!" in source, path)
            assertEquals(listOf("sdl2", "allegro"), generated.config.packages)
            assertEquals(RuntimeKind.SDL2, generated.config.runtime)
        }
    }

    @Test
    fun `console templates cover ncurses, modules and unit tests in C and C++`() {
        val console = ProjectTemplates.all.filter { it.category == TemplateCategory.CONSOLE }.map { it.id }
        assertEquals(listOf("console", "ncurses-tui", "multi-file", "unit-tests", "cython-mandelbrot"), console)
        assertEquals(listOf("ncursesw"), ProjectTemplates.byId("ncurses-tui")!!.requiredPackages)
        val expected = mapOf(
            "ncurses-tui" to (setOf("src/main.c") to setOf("src/main.cpp")),
            "multi-file" to (setOf("src/main.c", "src/grades.c", "include/grades.h") to
                setOf("src/main.cpp", "src/gradebook.cpp", "include/gradebook.hpp")),
            "unit-tests" to (setOf("src/main.c", "src/textutil.c", "include/textutil.h", "include/check.h") to
                setOf("src/main.cpp", "src/textutil.cpp", "include/textutil.hpp", "include/check.hpp")),
        )
        expected.forEach { (id, files) ->
            val template = ProjectTemplates.byId(id)!!
            listOf(Language.C to files.first, Language.CPP to files.second).forEach { (language, paths) ->
                val generated = template.generate("demo", ProjectOptions(language = language, buildSystem = BuildSystemKind.SINGLE))
                assertEquals(paths + ".gitignore", generated.files.keys, "$id $language")
                assertTrue(generated.files.values.all { it.isNotBlank() }, "$id $language")
            }
        }
        val tui = ProjectTemplates.byId("ncurses-tui")!!.generate("demo", ProjectOptions(language = Language.C))
        assertTrue("#include <ncurses.h>" in tui.files.getValue("src/main.c"))
        assertEquals(listOf("ncursesw"), tui.config.packages)
    }

    @Test
    fun `voxel sandbox example runs raylib and Box3D in a NativeActivity`() {
        val template = ProjectTemplates.byId("voxel-sandbox")!!
        assertEquals(listOf("raylib", "box3d"), template.requiredPackages)
        assertEquals(RuntimeKind.NATIVE_ACTIVITY, template.runtime)
        assertEquals(listOf(Language.CPP), template.languages)
        val generated = template.generate("Blocks", ProjectOptions(language = Language.CPP, buildSystem = BuildSystemKind.SINGLE))
        val source = generated.files.getValue("src/main.cpp")
        assertTrue("#include <box3d/box3d.h>" in source)
        assertTrue("InitWindow(0, 0, \"Blocks\")" in source)
        // Split into parts that share one header; the built-in build compiles every file in src/.
        val parts = listOf("game.hpp", "world.cpp", "player.cpp", "things.cpp", "ui.cpp")
        for (part in parts) assertTrue("src/$part" in generated.files, part)
        for (part in parts.drop(1) + "main.cpp") assertTrue("#include \"game.hpp\"" in generated.files.getValue("src/$part"), part)
        assertTrue(generated.files.values.none { "@PROJECT_NAME@" in it })
        assertEquals(listOf("raylib", "box3d"), generated.config.packages)
    }

    @Test
    fun `unsupported options fall back to the template defaults`() {
        val sfml = ProjectTemplates.byId("sfml")!!
        val generated = sfml.generate("demo", ProjectOptions(language = Language.C, standard = "c99", buildSystem = BuildSystemKind.NINJA))
        assertEquals(Language.CPP, generated.config.language)
        assertEquals(Language.CPP.defaultStandard, generated.config.standard)
        assertEquals(BuildSystemKind.SINGLE, generated.config.buildSystem)
        assertTrue(generated.files.keys.none { it == "CMakeLists.txt" || it == "Makefile" })
    }

    @Test
    fun `duplicate and invalid names are rejected`() = runBlocking<Unit> {
        val template = ProjectTemplates.all.first()
        assertIs<Outcome.Success<*>>(repository.create("demo", template))
        assertIs<Outcome.Failure>(repository.create("demo", template))
        assertIs<Outcome.Failure>(repository.create("../escape", template))
        assertIs<Outcome.Failure>(repository.create("", template))
    }

    @Test
    fun `a project key cannot name a folder outside the workspace`() = runBlocking<Unit> {
        val outside = Files.createTempDirectory("nf-outside").toFile()
        val stray = File(outside, "stray").apply { mkdirs() }
        File(stray, ProjectConfig.FILE_NAME).writeText("""{"name":"stray"}""")
        val relative = stray.relativeTo(workspace).path
        assertTrue(relative.startsWith(".."), relative)
        assertIs<Outcome.Failure>(repository.open(relative))
        assertIs<Outcome.Failure>(repository.open(".."))
        assertIs<Outcome.Failure>(repository.open(""))
        // An absolute path only opens a folder the user opened before.
        assertIs<Outcome.Failure>(repository.open(stray.path))
    }

    @Test
    fun `config round trips and unknown keys are ignored`() {
        val json = """{"name":"x","runtime":"sdl2","futureField":42}"""
        val config = ProjectJson.decodeFromString(ProjectConfig.serializer(), json)
        assertEquals(RuntimeKind.SDL2, config.runtime)
        assertEquals("io.nativeforge.user.x", config.export.packageId)
    }

    @Test
    fun `default package id is a valid java package`() {
        assertEquals("io.nativeforge.user.my_game", ProjectConfig.defaultPackageId("My Game"))
        assertEquals("io.nativeforge.user.app_3d", ProjectConfig.defaultPackageId("3D"))
        assertEquals("io.nativeforge.user.app", ProjectConfig.defaultPackageId("!!!"))
    }

    @Test
    fun `reload picks up edits made to nativeforge json while the project is open`() = runBlocking<Unit> {
        val opened = repository.create("Live", ProjectTemplates.all.first()).getOrNull()!!
        val file = File(opened.root, ProjectConfig.FILE_NAME)
        val edited = opened.config.copy(
            export = opened.config.export.copy(orientation = ExportSettings.Orientation.SENSOR_LANDSCAPE, immersive = true),
            runArguments = listOf("--fast"),
            compilerFlags = listOf("-DLIVE=1"),
        )
        // Written by hand, as the editor or a terminal would, not through saveConfig.
        file.writeText(ProjectJson.encodeToString(ProjectConfig.serializer(), edited))

        val reloaded = repository.reload(opened).getOrNull()!!
        assertEquals(edited, reloaded.config)
        assertEquals(opened.root, reloaded.root)
        assertEquals(opened.location, reloaded.location)
        assertEquals(opened.buildDirectory, reloaded.buildDirectory)
    }

    @Test
    fun `reload reports an invalid nativeforge json instead of keeping old settings silently`() = runBlocking<Unit> {
        val opened = repository.create("Broken", ProjectTemplates.all.first()).getOrNull()!!
        File(opened.root, ProjectConfig.FILE_NAME).writeText("{ \"name\": \"Broken\", ")
        val failure = assertIs<Outcome.Failure>(repository.reload(opened))
        assertTrue(ProjectConfig.FILE_NAME in failure.error.message, failure.error.message)

        File(opened.root, ProjectConfig.FILE_NAME).delete()
        assertIs<Outcome.Failure>(repository.reload(opened))
    }

    private fun File.readTextOrEmpty() = if (isFile) readText() else ""

    @Test
    fun `a project that fails half way does not block its name`() = runBlocking<Unit> {
        val broken = object : io.nativeforge.core.project.template.ProjectTemplate {
            override val id = "broken"
            override val displayName = "Broken"
            override val description = ""
            override val category = TemplateCategory.CONSOLE
            override val runtime = RuntimeKind.CONSOLE
            override val languages = listOf(Language.C)
            // The second file needs a folder where the first one is a file: the write fails.
            override fun generate(projectName: String, options: ProjectOptions) = io.nativeforge.core.project.template.GeneratedProject(
                ProjectConfig(projectName),
                linkedMapOf("src/main.c" to "int main(){}", "src/main.c/oops.c" to ""),
            )
        }
        assertIs<Outcome.Failure>(repository.create("Halfway", broken))
        assertTrue(!File(workspace, "Halfway").exists(), "the partial folder is removed")
        assertIs<Outcome.Success<*>>(repository.create("Halfway", ProjectTemplates.all.first()))
    }

    @Test
    fun `saving the configuration from two places at once never fails or leaves temporary files`() = runBlocking<Unit> {
        val project = repository.create("Busy", ProjectTemplates.all.first()).getOrNull()!!
        val results = (1..24).map { n ->
            async(Dispatchers.IO) { repository.saveConfig(project, project.config.copy(runArguments = listOf("run$n"))) }
        }.awaitAll()
        assertTrue(results.all { it.isSuccess }, results.filterIsInstance<Outcome.Failure>().joinToString { it.error.message })
        assertTrue(repository.reload(project).isSuccess)
        assertEquals(emptyList(), project.root.list()!!.filter { it.contains(ProjectConfig.FILE_NAME) && it != ProjectConfig.FILE_NAME })
    }
}
