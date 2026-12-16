package io.nativeforge.core.project.template

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

/** New projects can be built with Meson: a meson.build that lists the template's sources. */
class MesonTemplatesTest {

    private fun generate(id: String, language: Language = Language.CPP) =
        ProjectTemplates.byId(id)!!.generate("demo", ProjectOptions(language = language, buildSystem = BuildSystemKind.MESON))

    @Test
    fun `default templates offer meson`() {
        assertTrue(BuildSystemKind.MESON in SimpleTemplate.DEFAULT_BUILD_SYSTEMS)
        assertEquals(BuildSystemKind.MESON, generate("console", Language.C).config.buildSystem)
    }

    @Test
    fun `console projects are executables that list every source and use the chosen standard`() {
        val project = generate("console", Language.C)
        val meson = project.files.getValue("meson.build")
        assertTrue("project('demo', 'c'" in meson, meson)
        assertTrue("'c_std=c17'" in meson, meson)
        assertTrue("executable('main'" in meson, meson)
        project.files.keys.filter { it.startsWith("src/") && (it.endsWith(".c") || it.endsWith(".cpp")) }.forEach { source ->
            assertTrue("'$source'" in meson, "$source is not listed: $meson")
        }
        assertFalse("shared_library" in meson)
        assertTrue("include_directories('src')" in meson, meson)
    }

    @Test
    fun `projects with an include folder add it`() {
        val meson = generate("unit-tests").files.getValue("meson.build")
        assertTrue("include_directories('src', 'include')" in meson, meson)
    }

    @Test
    fun `graphical projects are shared libraries in NativeForge and executables with pkg-config elsewhere`() {
        val meson = generate("sdl3").files.getValue("meson.build")
        assertTrue("meson.get_external_property('nativeforge', false)" in meson, meson)
        assertTrue("shared_library('main'" in meson, meson)
        assertTrue("dependency('sdl3')" in meson, meson)
        assertTrue("'cpp_std=c++20'" in meson, meson)
    }

    @Test
    fun `android only projects refuse to configure elsewhere`() {
        val meson = generate("opengles", Language.C).files.getValue("meson.build")
        assertTrue("error(" in meson, meson)
        assertTrue("shared_library('main'" in meson, meson)
    }

    @Test
    fun `strings in meson build are quoted`() {
        assertEquals("'it\\'s a \\\\ path'", TemplateSources.mesonString("it's a \\ path"))
    }
}
