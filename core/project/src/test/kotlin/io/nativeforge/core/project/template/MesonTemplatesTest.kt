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
    fun `shared libraries take the entry point link arguments from the native file`() {
        listOf(generate("opengles", Language.C), generate("sfml"), generate("raylib", Language.C)).forEach { project ->
            val meson = project.files.getValue("meson.build")
            assertTrue("entry = meson.get_external_property('nativeforge_entry_link_args', [])" in meson, meson)
            assertTrue("shared_library('main', sources, include_directories: inc, link_args: entry)" in meson, meson)
        }
        assertFalse("nativeforge_entry_link_args" in generate("console", Language.C).files.getValue("meson.build"))
    }

    @Test
    fun `strings in meson build are quoted`() {
        assertEquals("'it\\'s a \\\\ path'", TemplateSources.mesonString("it's a \\ path"))
    }

    @Test
    fun `the cython example is a meson project with its own meson build`() {
        val template = ProjectTemplates.byId("cython-mandelbrot")!!
        assertEquals(listOf(BuildSystemKind.MESON), template.buildSystems)
        assertEquals(listOf("cython"), template.requiredPackages)
        val project = template.generate("mandel", ProjectOptions(language = Language.C))
        assertEquals(BuildSystemKind.MESON, project.config.buildSystem)
        val meson = project.files.getValue("meson.build")
        assertTrue("project('mandel', 'c', 'cython'" in meson, meson)
        assertTrue("'--embed'" in meson && "py.dependency(embed: true)" in meson, meson)
        assertTrue("cdef extern from \"stats.h\"" in project.files.getValue("src/main.pyx"))
        assertTrue(project.files.keys.containsAll(listOf("src/stats.c", "src/stats.h")))
    }
}
