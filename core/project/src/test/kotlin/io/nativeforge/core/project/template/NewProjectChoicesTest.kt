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
