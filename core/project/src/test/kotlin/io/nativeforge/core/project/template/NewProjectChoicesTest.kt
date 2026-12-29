package io.nativeforge.core.project.template

import io.nativeforge.core.project.ProjectNameValidator
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class NewProjectChoicesTest {

    @Test
    fun emptyQueryKeepsEveryTemplateInOrder() {
        assertEquals(ProjectTemplates.all, ProjectTemplates.search(""))
        assertEquals(ProjectTemplates.all, ProjectTemplates.search("   "))
    }

    @Test
    fun categoryFiltersTemplates() {
        val examples = ProjectTemplates.search("", TemplateCategory.EXAMPLE)
        assertTrue(examples.isNotEmpty())
        assertTrue(examples.all { it.category == TemplateCategory.EXAMPLE })
        assertEquals(ProjectTemplates.all.count { it.category == TemplateCategory.EXAMPLE }, examples.size)
    }

    /** The most complete projects come first, so they are found without scrolling. New examples go where their size fits. */
    @Test
    fun examplesGoFromMostToLeastComplex() {
        assertEquals(
            listOf(
                // Complete tools and games, split into several files.
                "sdl3-inode", "voxel-sandbox", "sdl3-claquete", "sdl3-vigil", "sdl3-chess", "raylib-netscan", "sdl3-tagshell", "raylib-bluetooth", "cython-quanta",
                "ncurses-bitsmith", "sdl3-spacemap", "imgui-strata", "lvgl-tracer", "raylib-seismo",
                "sdl3-pixelcam", "sdl3-fieldbook",
                // Whole apps around one subject.
                "sdl3-nfc", "slint-dashboard", "sdl3-file-explorer", "sdl3-documents", "android-raylib", "sdl3-snake",
                "lvgl-tasks", "android-console", "sdl3-synth",
                // Short demos of a library.
                "raylib-3d-physics", "raylib-textured-model", "gles-cube", "sqlite-todo", "raylib-paint", "lua-console", "lvgl-calculator",
                "json-contacts", "raylib-physics", "ecs-particles", "lvgl-widgets-demo",
            ),
            ProjectTemplates.search("", TemplateCategory.EXAMPLE).map { it.id },
        )
    }

    @Test
    fun queryMatchesNamesAndLibrariesIgnoringCase() {
        val raylib = ProjectTemplates.search("RAYLIB")
        assertTrue(raylib.any { it.id == "raylib" })
        assertTrue(raylib.all { t -> "raylib" in (t.displayName + t.description + t.id + t.requiredPackages).lowercase() })
        // Every word has to match.
        assertTrue(ProjectTemplates.search("raylib zzzz-no-such-word").isEmpty())
    }

    @Test
    fun suggestedNamesAreValidAndFree() {
        assertEquals("my_raylib", ProjectNameValidator.suggest("raylib") { false })
        val taken = setOf("my_raylib_3d_physics", "my_raylib_3d_physics_2")
        val name = ProjectNameValidator.suggest("raylib-3d-physics") { it in taken }
        assertEquals("my_raylib_3d_physics_3", name)
        ProjectTemplates.all.forEach { template ->
            assertNull(ProjectNameValidator.validate(ProjectNameValidator.suggest(template.id) { false }), template.id)
        }
        assertNull(ProjectNameValidator.validate(ProjectNameValidator.suggest("") { false }))
    }
}
