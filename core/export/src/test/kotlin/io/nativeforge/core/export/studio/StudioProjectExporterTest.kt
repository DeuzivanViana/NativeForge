package io.nativeforge.core.export.studio

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.ProjectJson
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.runtime.LaunchSpec
import org.apache.commons.compress.archivers.zip.ZipFile
import java.io.File
import java.nio.file.Files
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import javax.xml.parsers.DocumentBuilderFactory
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** Uses the repository's real Gradle files and manifest, so a renamed mark or attribute fails here and not on a computer. */
class StudioProjectExporterTest {
    private val folder: File = Files.createTempDirectory("nf-studio").toFile()
    private val root = File(folder, "project").apply { mkdirs() }
    private val repository = File("../..")
    private val settings = ExportSettings(
        appName = "@Rock & \"Roll\" <\\n>",
        packageId = "com.example.rock",
        versionCode = 7,
        versionName = "1.0\$beta",
        orientation = ExportSettings.Orientation.SENSOR_LANDSCAPE,
        permissions = listOf("android.permission.INTERNET"),
    )

    @AfterTest
    fun tearDown() {
        folder.deleteRecursively()
    }

    private fun template() = File(folder, "template.zip").also { file ->
        ZipOutputStream(file.outputStream()).use { zip ->
            fun put(name: String, content: ByteArray) {
                zip.putNextEntry(ZipEntry(name))
                zip.write(content)
            }
            // What the IDE's build fills in.
            val versions = Regex("@([A-Z_]+_VERSION|COMPILE_SDK|MIN_SDK)@")
            listOf("settings.gradle.kts", "app/build.gradle.kts").forEach { name ->
                put(name, File(repository, "studio-template/$name").readText().replace(versions, "36").toByteArray())
            }
            put("app/src/main/AndroidManifest.xml", File(repository, "runtime-template/src/main/AndroidManifest.xml").readBytes())
            put("app/src/main/res/drawable-nodpi/nf_app_icon.png", "default icon".toByteArray())
            put("gradlew", "#!/bin/sh".toByteArray())
            put(StudioProjectExporter.PACKAGE_INDEX, "{}".toByteArray())
            put(StudioProjectExporter.PACKAGE_URLS, "https://example.com/a\nhttps://example.com/b\n".toByteArray())
        }
    }

    private fun export(config: ProjectConfig, settings: ExportSettings = this.settings, packages: List<StudioPackage> = emptyList(), icon: ByteArray? = null): Map<String, String> {
        val request = StudioExportRequest(template(), File(folder, "out.zip"), Project(root, config), settings, packages, icon, "the notices")
        val result = StudioProjectExporter().export(request)
        assertIs<Outcome.Success<File>>(result, result.errorOrNull()?.message)
        return ZipFile.builder().setFile(result.value).get().use { zip ->
            zip.entries.asSequence().associate { entry ->
                if (entry.name.endsWith("/gradlew")) assertEquals(0b111_101_101, entry.unixMode and 0b111_111_111, "gradlew can be run")
                entry.name.removePrefix("Rock/") to zip.getInputStream(entry).readBytes().decodeToString()
            }
        }
    }

    private fun file(path: String, text: String = path) = File(root, path).apply { parentFile.mkdirs(); writeText(text) }

    @Test
    fun `the project goes in unchanged, without build output, next to what the app starts`() {
        file("nativeforge.json", "{}")
        file("src/main.c")
        file("assets/level.txt")
        file("lib/libown.a")
        file("build/old.txt")
        val library = StudioPackage("sdl3", "3.4", mapOf("aarch64" to StudioArchive("aarch64/sdl3.tar.xz", "abc")), runtimeLibraries = listOf("lib/libSDL3.so"))
        val files = export(ProjectConfig(name = "Rock", runtime = RuntimeKind.SDL3, runArguments = listOf("--level", "2")), packages = listOf(library))

        assertEquals("src/main.c", files["app/src/main/cpp/src/main.c"])
        assertContains(files, "app/src/main/cpp/assets/level.txt")
        assertContains(files, "app/src/main/cpp/lib/libown.a")
        assertFalse(files.keys.any { "old.txt" in it || "nativeforge-export" in it })
        assertEquals("the notices", files["app/src/main/assets/THIRD_PARTY_LICENSES.txt"])
        assertEquals("default icon", files["app/src/main/res/drawable-nodpi/nf_app_icon.png"])
        val launch = ProjectJson.decodeFromString(LaunchSpec.serializer(), files.getValue("app/src/main/assets/nativeforge/launch.json"))
        assertEquals(RuntimeKind.SDL3, launch.runtime)
        assertEquals(listOf("--level", "2"), launch.arguments)
        assertEquals(listOf("libc++_shared.so", "libSDL3.so"), launch.preloadLibraries)
    }

    @Test
    fun `the project's own icon replaces the default`() {
        assertEquals("mine", export(ProjectConfig(name = "Rock"), icon = "mine".toByteArray())["app/src/main/res/drawable-nodpi/nf_app_icon.png"])
    }

    @Test
    fun `libraries that Make left next to the sources stay out`() {
        file("Makefile")
        file("libbuilt.a", "!<arch>\nx")
        assertFalse(export(ProjectConfig(name = "Rock", buildSystem = BuildSystemKind.MAKE)).keys.any { it.endsWith("libbuilt.a") })
    }

    @Test
    fun `the Gradle files carry the export settings as literal text`() {
        val gradle = export(ProjectConfig(name = "Rock")).getValue("app/build.gradle.kts")
        assertContains(gradle, "applicationId = \"com.example.rock\"")
        assertContains(gradle, "versionCode = 7")
        assertContains(gradle, "versionName = \"1.0\\\$beta\"")
        assertContains(gradle, "path = file(\"../nativeforge/builtin/CMakeLists.txt\")")
        assertContains(gradle, "projectAssets")
        assertFalse(Regex("@[A-Z_]+@").containsMatchIn(gradle))
        assertFalse("projectAssets" in export(ProjectConfig(name = "Rock"), settings.copy(bundleAssets = false)).getValue("app/build.gradle.kts"))
    }

    @Test
    fun `CMake targets and presets reach Gradle`() {
        val config = ProjectConfig(name = "Rock", buildSystem = BuildSystemKind.CMAKE, cmakeTarget = "game", runTarget = "demo", cmakePreset = "dev", cmakeReleasePreset = "fast")
        val gradle = export(config).getValue("app/build.gradle.kts")
        assertContains(gradle, "targets += listOf(\"game\", \"demo\")")
        assertContains(gradle, "nativeForgeBuild(\"Debug\", \"--preset=dev\")")
        assertContains(gradle, "nativeForgeBuild(\"Release\", \"--preset=fast\")")
        assertContains(gradle, "src/main/cpp/CMakeLists.txt")
    }

    @Test
    fun `a project that needs a newer CMake gets it and says how to install it`() {
        val config = ProjectConfig(name = "Rock", buildSystem = BuildSystemKind.CMAKE)
        fun version(files: Map<String, String>) = Regex("version = \"(.*)\"").find(files.getValue("app/build.gradle.kts"))?.groupValues?.get(1)

        file("CMakeLists.txt", "cmake_minimum_required(VERSION 3.22...4.2)")
        val usual = export(config)
        assertEquals("3.22.1", version(usual))
        assertFalse("sdkmanager \"cmake" in usual.getValue("README.md"))

        file("CMakeLists.txt", "# comment\nCMAKE_MINIMUM_REQUIRED( VERSION 3.28 )")
        val newer = export(config)
        assertEquals("3.31.6", version(newer))
        assertContains(newer.getValue("README.md"), "sdkmanager \"cmake;3.31.6\"")

        file("CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)")
        file("CMakePresets.json", "{\"version\": 6}")
        assertEquals("3.22.1", version(export(config)), "the presets are not used")
        assertEquals("3.31.6", version(export(config.copy(cmakePreset = "dev"))))
    }

    @Test
    fun `the manifest keeps special characters of the name and gets orientation and permissions`() {
        val text = export(ProjectConfig(name = "Rock")).getValue("app/src/main/AndroidManifest.xml")
        val manifest = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(text.byteInputStream()).documentElement
        val application = manifest.getElementsByTagName("application").item(0) as org.w3c.dom.Element
        // The resource compiler reads \@ as @ and \\ as \.
        assertEquals("\\@Rock & \"Roll\" <\\\\n>", application.getAttribute("android:label"))
        val permissions = manifest.getElementsByTagName("uses-permission")
        assertTrue((0 until permissions.length).any { (permissions.item(it) as org.w3c.dom.Element).getAttribute("android:name") == "android.permission.INTERNET" })
        val hosts = manifest.getElementsByTagName("activity").let { list -> (0 until list.length).map { list.item(it) as org.w3c.dom.Element } }
            .filter { it.getAttribute("android:name").endsWith("ProgramActivity") }
        assertEquals(3, hosts.size)
        assertTrue(hosts.all { it.getAttribute("android:screenOrientation") == "sensorLandscape" })
    }

    @Test
    fun `invalid settings are refused`() {
        val request = StudioExportRequest(template(), File(folder, "out.zip"), Project(root, ProjectConfig(name = "Rock")), settings.copy(packageId = "no\"quotes"), emptyList())
        assertIs<Outcome.Failure>(StudioProjectExporter().export(request))
    }

    @Test
    fun `CMake gets flags without expanding them and packages with their checksums`() {
        val config = ProjectConfig(name = "Rock", language = Language.C, standard = "c17", compilerFlags = listOf("-DHOME=\"\$HOME\"", "-DP=a\\b"))
        val pkg = StudioPackage("sdl3", "3.4", mapOf("aarch64" to StudioArchive("aarch64/sdl3.tar.xz", "abc"), "arm" to StudioArchive("arm/sdl3.tar.xz", "def")), linkLibraries = listOf("SDL3"))
        val cmake = StudioCMake.projectFile(Project(root, config), listOf(pkg), listOf("https://example.com/a"))
        assertContains(cmake, """set(NF_COMPILER_FLAGS "-DHOME=\"\${'$'}HOME\"" "-DP=a\\b")""")
        assertContains(cmake, "set(NF_BUILD_SYSTEM \"BUILTIN\")")
        assertContains(cmake, "set(NF_C_STANDARD \"c17\")")
        assertContains(cmake, "set(NF_CXX_STANDARD \"${Language.CPP.defaultStandard}\")")
        assertContains(cmake, "  ARM \"arm/sdl3.tar.xz\" def\n")
        assertContains(cmake, "  LINK \"SDL3\"\n")
    }

    @Test
    fun `every bundled Slint version has a compiler for computers`() {
        val index = File(repository, "app/bundled-packages/index.json").readText()
        val versions = Regex(""""name": "slint",\s*"version": "([^"]+)"""").findAll(index).map { it.groupValues[1] }.toSet()
        assertTrue(versions.isNotEmpty())
        assertEquals(emptySet(), versions - StudioCMake.SLINT_COMPILERS.keys, "add the checksums of the new release to SLINT_COMPILERS")
    }
}
