package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The Kortavo example: a video editor in layers. */
class KortavoTemplateTest {

    private val project =
        ProjectTemplates.byId("sdl3-kortavo")!!.generate("demo", ProjectOptions(language = Language.CPP, buildSystem = BuildSystemKind.CMAKE))

    @Test
    fun `the project has every file of the resource folder`() {
        val folder = File(checkNotNull(javaClass.getResource("/io/nativeforge/core/project/templates/sdl3-kortavo")).toURI())
        val written = folder.walkTopDown().filter { it.isFile }.map { it.relativeTo(folder).invariantSeparatorsPath }.toSet()
        assertEquals(written, project.files.keys - ".gitignore")
    }

    @Test
    fun `it builds with CMake and brings its tests`() {
        assertEquals(BuildSystemKind.CMAKE, project.config.buildSystem)
        assertEquals(RuntimeKind.SDL3, project.config.runtime)
        assertEquals("c++20", project.config.standard)
        assertEquals(listOf("sdl3", "sdl3-image", "sdl3-ttf", "nlohmann-json", "opengles", "android-bridge", "whisper"), project.config.packages)
        val cmake = project.files.getValue("CMakeLists.txt")
        assertTrue("project(demo LANGUAGES C CXX)" in cmake && "add_library(main SHARED src/main.cpp)" in cmake)
        assertTrue("add_test(NAME kortavo_tests" in cmake)
        assertTrue(project.files.values.none { "@PROJECT_NAME@" in it })
    }

    @Test
    fun `exported apps may record a voice and save to the gallery of old phones`() {
        val permissions = project.config.export.permissions
        listOf(AppPermission.MICROPHONE, AppPermission.STORAGE).forEach { assertTrue(it.isIn(permissions), it.name) }
    }

    @Test
    fun `only the platform layer and main know SDL and Android, and only gl and platform OpenGL`() {
        fun users(vararg includes: String) =
            project.files.filterKeys { it.startsWith("src/") }.filterValues { text -> includes.any { "#include <$it" in text } }.keys
        val system = users("SDL3", "nf/", "media/Ndk", "jni")
        assertTrue(system.isNotEmpty() && system.all { it.startsWith("src/platform/") || it == "src/main.cpp" }, system.toString())
        val graphics = users("GLES", "EGL")
        assertTrue(graphics.isNotEmpty() && graphics.all { it.startsWith("src/platform/") || it.startsWith("src/gl/") }, graphics.toString())
    }

    @Test
    fun `a speech recognizer has its place`() {
        assertTrue("class Transcriber" in project.files.getValue("src/captions/transcriber.h"))
        assertTrue("captions::Transcribers transcribers(" in project.files.getValue("src/main.cpp"))
        val whisperUsers = project.files.filterValues { "#include <whisper.h>" in it }.keys
        assertEquals(setOf("src/speech/whisper_transcriber.cpp"), whisperUsers)
        assertTrue("transcribers()" in project.files.getValue("docs/CAPTIONS.md"))
    }
}
