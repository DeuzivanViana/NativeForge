package io.nativeforge.core.project.model

import io.nativeforge.core.project.ProjectJson
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplates
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ProjectAppearanceTest {

    @Test
    fun `older project files load with the automatic appearance`() {
        val old = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"game","runtime":"sdl3"}""")
        assertEquals(ProjectAppearance(), old.appearance)
        assertTrue(old.appearance.isAutomatic)
        assertNull(old.appearance.chosenIcon)
        assertNull(old.appearance.chosenColor)
    }

    @Test
    fun `the automatic icon follows the runtime as before`() {
        val auto = ProjectAppearance()
        assertEquals(ProjectIcon.TERMINAL, auto.iconFor(RuntimeKind.CONSOLE))
        assertEquals(ProjectIcon.LAYERS, auto.iconFor(RuntimeKind.SDL3))
        assertEquals(ProjectIcon.LAYERS, auto.iconFor(RuntimeKind.SDL2))
        assertEquals(ProjectIcon.GAMEPAD, auto.iconFor(RuntimeKind.NATIVE_ACTIVITY))
    }

    @Test
    fun `a chosen icon and colour round-trip through nativeforge json`() {
        val config = ProjectConfig(name = "game", appearance = ProjectAppearance.of(ProjectIcon.ROCKET, ProjectColor.ORANGE))
        val text = ProjectJson.encodeToString(ProjectConfig.serializer(), config)
        assertTrue("\"icon\": \"rocket\"" in text, text)
        assertTrue("\"color\": \"orange\"" in text, text)
        val read = ProjectJson.decodeFromString(ProjectConfig.serializer(), text).appearance
        assertEquals(ProjectIcon.ROCKET, read.iconFor(RuntimeKind.CONSOLE))
        assertEquals(ProjectColor.ORANGE, read.chosenColor)
    }

    @Test
    fun `unknown ids from a newer IDE fall back to automatic instead of failing`() {
        val text = """{"name":"game","runtime":"console","appearance":{"icon":"hologram","color":"ultraviolet"}}"""
        val appearance = ProjectJson.decodeFromString(ProjectConfig.serializer(), text).appearance
        assertEquals(ProjectIcon.TERMINAL, appearance.iconFor(RuntimeKind.CONSOLE))
        assertNull(appearance.chosenColor)
    }

    @Test
    fun `ids are unique, lowercase and auto is reserved`() {
        val iconIds = ProjectIcon.entries.map { it.id }
        val colorIds = ProjectColor.entries.map { it.id }
        assertEquals(iconIds.size, iconIds.toSet().size)
        assertEquals(colorIds.size, colorIds.toSet().size)
        (iconIds + colorIds).forEach { id ->
            assertTrue(id.matches(Regex("[a-z0-9-]+")), id)
            assertTrue(id != ProjectAppearance.AUTO, id)
        }
        ProjectIcon.entries.forEach { assertEquals(it, ProjectIcon.fromId(it.id)) }
        ProjectColor.entries.forEach { assertEquals(it, ProjectColor.fromId(it.id)) }
    }

    @Test
    fun `colours are opaque`() {
        ProjectColor.entries.forEach { assertEquals(0xFF, (it.argb ushr 24).toInt() and 0xFF, it.id) }
    }

    @Test
    fun `initials take the first letters of the name's words`() {
        assertEquals("MG", ProjectAppearance.initials("my_game"))
        assertEquals("RA", ProjectAppearance.initials("raylib"))
        assertEquals("V3", ProjectAppearance.initials("voxel-3d-sandbox"))
        assertEquals("HD", ProjectAppearance.initials("helloDemo"))
        assertEquals("A", ProjectAppearance.initials("a"))
        assertEquals("?", ProjectAppearance.initials("__"))
    }

    @Test
    fun `new projects keep the appearance chosen when they are created`() {
        val chosen = ProjectAppearance.of(ProjectIcon.MUSIC, ProjectColor.PINK)
        val template = ProjectTemplates.all.first()
        val options = template.defaultOptions().copy(appearance = chosen)
        assertEquals(chosen, template.generate("synth", options).config.appearance)
        assertEquals(ProjectAppearance(), template.generate("plain").config.appearance)
    }
}
