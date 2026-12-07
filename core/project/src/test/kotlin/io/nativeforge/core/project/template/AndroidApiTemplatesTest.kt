package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.RuntimeKind
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

/** The examples that call Android's own APIs, and every template's generated files. */
class AndroidApiTemplatesTest {

    private fun generate(id: String, language: Language, buildSystem: BuildSystemKind = BuildSystemKind.SINGLE) =
        ProjectTemplates.byId(id)!!.generate("demo", ProjectOptions(language = language, buildSystem = buildSystem))

    @Test
    fun `terminal example links the NDK libraries and builds as C or C++ from one source`() {
        val c = generate("android-console", Language.C)
        val cpp = generate("android-console", Language.CPP)
        assertEquals(RuntimeKind.CONSOLE, c.config.runtime)
        assertEquals(listOf("-landroid", "-llog"), c.config.linkerFlags)
        assertEquals(c.files.getValue("src/main.c"), cpp.files.getValue("src/main.cpp"))
        val source = c.files.getValue("src/main.c")
        assertTrue("#include <android/sensor.h>" in source && "__android_log_print" in source)
        assertTrue("#define LOG_TAG \"demo\"" in source)
    }

    @Test
    fun `raylib example uses the NDK and JNI on a NativeActivity`() {
        val project = generate("android-raylib", Language.CPP)
        assertEquals(RuntimeKind.NATIVE_ACTIVITY, project.config.runtime)
        assertEquals(listOf("raylib"), project.config.packages)
        assertEquals(listOf("-landroid", "-llog"), project.config.linkerFlags)
        val source = project.files.getValue("src/main.cpp")
        assertTrue("#include <jni.h>" in source && "GetAndroidApp()" in source && "ASensorManager_createEventQueue" in source)
    }

    @Test
    fun `NFC example runs on SDL3, declares the NFC permission and calls the host's NfcReader`() {
        val c = generate("sdl3-nfc", Language.C)
        val cpp = generate("sdl3-nfc", Language.CPP)
        listOf(c, cpp).forEach { project ->
            assertEquals(RuntimeKind.SDL3, project.config.runtime)
            assertEquals(listOf("sdl3"), project.config.packages)
            assertEquals(listOf("android.permission.NFC"), project.config.export.permissions)
            assertTrue(AppPermission.NFC.isIn(project.config.export.permissions))
        }
        for (source in listOf(c.files.getValue("src/main.c"), cpp.files.getValue("src/main.cpp"))) {
            assertTrue("#include <jni.h>" in source && "SDL_GetAndroidActivity()" in source)
            // Names and signatures of feature/runner's NfcReader, which programs find by name through JNI.
            assertTrue("\"io.nativeforge.feature.runner.NfcReader\"" in source)
            listOf(
                "\"start\", \"(Landroid/app/Activity;)I\"",
                "\"stop\", \"(Landroid/app/Activity;)V\"",
                "\"status\", \"(Landroid/content/Context;)I\"",
                "\"poll\", \"()Landroid/nfc/Tag;\"",
                "\"openSettings\", \"(Landroid/app/Activity;)Z\"",
            ).forEach { method -> assertTrue(method in source, "missing $method") }
            assertTrue("getCachedNdefMessage" in source && "getTechList" in source)
        }
    }

    @Test
    fun `templates without permissions export none`() {
        assertEquals(emptyList(), generate("sdl3-snake", Language.C).config.export.permissions)
    }

    @Test
    fun `linker flags survive every build system`() {
        BuildSystemKind.entries.filter { it in SimpleTemplate.DEFAULT_BUILD_SYSTEMS }.forEach { system ->
            assertEquals(listOf("-landroid", "-llog"), generate("android-console", Language.C, system).config.linkerFlags)
        }
    }

    @Test
    fun `every template generates its files for every language it offers`() {
        ProjectTemplates.all.forEach { template ->
            template.languages.forEach { language ->
                val project = template.generate("demo", ProjectOptions(language = language))
                val sources = project.files.filterKeys { it.startsWith("src/") }
                assertTrue(sources.isNotEmpty(), "${template.id} ($language) has no sources")
                sources.forEach { (path, text) -> assertTrue(text.isNotBlank(), "${template.id}: $path is empty") }
            }
        }
    }
}
