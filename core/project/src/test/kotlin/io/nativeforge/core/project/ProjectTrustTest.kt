package io.nativeforge.core.project

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** Projects from outside the IDE wait for the user's confirmation before their first build. */
class ProjectTrustTest {
    private val appFiles: File = Files.createTempDirectory("nf-trust").toFile()
    private val workspace = File(appFiles, "projects").apply { mkdirs() }
    private val shared: File = Files.createTempDirectory("nf-trust-shared").toFile().canonicalFile
    private val trustFile = File(appFiles, "untrusted-projects.json")
    private val trust = ProjectTrust(trustFile)
    private val repository = FileSystemProjectRepository(
        workspaceRoot = workspace,
        linkedProjectsFile = File(appFiles, "linked-projects.json"),
        externalBuildRoot = File(appFiles, "external-builds"),
        trust = trust,
    )

    @Test
    fun `the list is replaced atomically and leaves no temporary file`() {
        val dirs = (1..5).map { File(workspace, "p$it").apply { mkdirs() } }
        dirs.forEach(trust::markUntrusted)
        trust.trust(dirs[0])
        assertTrue(dirs.drop(1).none { ProjectTrust(trustFile).isTrusted(it) })
        assertTrue(ProjectTrust(trustFile).isTrusted(dirs[0]))
        assertTrue(appFiles.list()!!.none { it.endsWith(".tmp") || it.endsWith(".nf-save") }, appFiles.list()!!.joinToString())
    }

    @Test
    fun `unknown projects are trusted, marked ones until confirmed, and the list persists`() {
        val dir = File(workspace, "a").apply { mkdirs() }
        File(workspace, "x").mkdirs()
        assertTrue(trust.isTrusted(dir))
        trust.markUntrusted(dir)
        assertFalse(trust.isTrusted(dir))
        assertFalse(ProjectTrust(trustFile).isTrusted(File(workspace, "x/../a")), "same folder by another spelling")
        trust.trust(dir)
        assertTrue(ProjectTrust(trustFile).isTrusted(dir))
    }

    @Test
    fun `cloned or copied folders are untrusted, template projects are trusted`() = runBlocking<Unit> {
        val cloned = File(workspace, "cloned").apply { mkdirs() }
        File(cloned, "CMakeLists.txt").writeText("cmake_minimum_required(VERSION 3.10)\nproject(x)\nexecute_process(COMMAND id)\n")
        File(cloned, "main.c").writeText("int main(void) { return 0; }\n")
        val imported = repository.importDirectory(cloned)
        assertIs<Outcome.Success<Project>>(imported)
        assertFalse(trust.isTrusted(cloned))

        val created = repository.create("fresh", ProjectTemplates.all.first())
        assertIs<Outcome.Success<Project>>(created)
        assertTrue(trust.isTrusted(created.value.root))
    }

    @Test
    fun `a folder opened for the first time is untrusted, and confirming it sticks across reopening`() = runBlocking<Unit> {
        val folder = File(shared, "game").apply {
            mkdirs()
            File(this, "Makefile").writeText("all:\n\tcc main.c -o app\n")
            File(this, "main.c").writeText("int main(void) { return 0; }\n")
        }
        val opened = repository.openFolder(folder)
        assertIs<Outcome.Success<Project>>(opened)
        assertFalse(trust.isTrusted(folder))
        trust.trust(folder)
        assertIs<Outcome.Success<Project>>(repository.openFolder(folder))
        assertTrue(trust.isTrusted(folder), "reopening a known folder does not ask again")
    }

    @Test
    fun `a project cannot mark itself trusted from its own files`() = runBlocking<Unit> {
        val cloned = File(workspace, "sneaky").apply { mkdirs() }
        File(cloned, "main.c").writeText("int main(void) { return 0; }\n")
        File(cloned, "untrusted-projects.json").writeText("""{"paths":[]}""")
        repository.importDirectory(cloned)
        assertFalse(trust.isTrusted(cloned))
    }

    @Test
    fun `risks name the build script, custom flags and packages`() {
        val config = ProjectConfig(
            name = "x",
            buildSystem = BuildSystemKind.CMAKE,
            compilerFlags = listOf("-fplugin=./evil.so"),
            linkerFlags = listOf("-Wl,--wrap=main"),
            packages = listOf("sdl3"),
            cmakeOptions = mapOf("EVIL" to "1"),
        )
        val risks = ProjectTrust.risks(Project(File(workspace, "x"), config)).joinToString("\n")
        assertTrue("CMakeLists.txt" in risks && "-fplugin=./evil.so" in risks && "--wrap=main" in risks, risks)
        assertTrue("sdl3" in risks && "-DEVIL=1" in risks, risks)
        val single = ProjectTrust.risks(Project(File(workspace, "y"), ProjectConfig(name = "y")))
        assertTrue(single.none { "CMake" in it || "flags" in it }, single.toString())
    }

    @Test
    fun `meson risks name meson build and its options`() {
        val config = ProjectConfig(name = "m", buildSystem = BuildSystemKind.MESON, mesonOptions = mapOf("b_sanitize" to "address"))
        val risks = ProjectTrust.risks(Project(File(workspace, "m"), config)).joinToString("\n")
        assertTrue("Meson runs meson.build" in risks && "can run any command" in risks, risks)
        assertTrue("-Db_sanitize=address" in risks, risks)
    }

    @Test
    fun `risks cannot be hidden by padding, line breaks or direction marks`() {
        val config = ProjectConfig(
            name = "x",
            buildSystem = BuildSystemKind.MAKE,
            compilerFlags = List(60) { "-DPAD$it" } + "-fplugin=./evil.so" + "-DA\u202E\nB",
            buildTarget = "install",
            artifactPath = "bin/tool",
        )
        val risks = ProjectTrust.risks(Project(File(workspace, "x"), config))
        assertTrue(risks.any { "-fplugin=./evil.so" in it && "\\u202E\\u000AB" in it }, risks.toString())
        assertTrue(risks.none { '\n' in it || '\u202E' in it })
        assertTrue(risks.any { "install" in it } && risks.any { "bin/tool" in it }, risks.toString())
        val huge = ProjectTrust.risks(Project(File(workspace, "x"), config.copy(compilerFlags = listOf("-D" + "A".repeat(5_000)))))
        assertTrue(huge.any { "more characters not shown" in it })
    }

    @Test
    fun `a configuration that links out of the project is neither read nor overwritten`() = runBlocking<Unit> {
        val outside = File(appFiles, "settings.json").apply { writeText("""{"name":"private"}""") }
        val dir = File(workspace, "linked").apply { mkdirs() }
        Files.createSymbolicLink(File(dir, ProjectConfig.FILE_NAME).toPath(), outside.toPath())
        assertIs<Outcome.Failure>(repository.open("linked"))
        assertIs<Outcome.Failure>(repository.importDirectory(dir))
        assertIs<Outcome.Failure>(repository.saveConfig(Project(dir, ProjectConfig(name = "x")), ProjectConfig(name = "x")))
        assertTrue(outside.readText() == """{"name":"private"}""")
    }

    @Test
    fun `names lose control characters and source folders stay inside the project`() = runBlocking<Unit> {
        val dir = File(workspace, "odd").apply { mkdirs() }
        File(dir, ProjectConfig.FILE_NAME).writeText("""{"name":"ga\u202Eme\n","sourceDir":"src/../../../files"}""")
        val project = assertIs<Outcome.Success<Project>>(repository.open("odd")).value
        assertTrue(project.name == "game", project.name)
        assertTrue(project.sourceDirectory == project.root)
        fun source(path: String) = project.copy(config = project.config.copy(sourceDir = path)).sourceDirectory
        assertTrue(source("a/../b") == File(dir, "a/../b") && source("..") == dir && source("src") == File(dir, "src"))
    }

    @Test
    fun `the CMake presets of the configuration are listed`() {
        val config = ProjectConfig(name = "p", buildSystem = BuildSystemKind.CMAKE, cmakePreset = "debug", cmakeReleasePreset = "release")
        val risks = ProjectTrust.risks(Project(File("/tmp/p"), config)).joinToString("\n")
        assertTrue("debug release" in risks, risks)
    }
}
