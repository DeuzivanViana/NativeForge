package io.nativeforge.core.project.model

import io.nativeforge.core.project.ProjectJson
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class MesonConfigTest {

    @Test
    fun `meson is stored as meson and needs the meson package`() {
        val config = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"m","buildSystem":"meson"}""")
        assertEquals(BuildSystemKind.MESON, config.buildSystem)
        assertEquals("meson.build", BuildSystemKind.MESON.scriptFile)
        assertEquals(listOf("meson"), BuildSystemKind.MESON.toolPackages)
        assertTrue(BuildSystemKind.entries.filter { it != BuildSystemKind.MESON }.all { it.toolPackages.isEmpty() })
    }

    @Test
    fun `older project files load without meson options and not read-only, and both round-trip`() {
        val old = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"game"}""")
        assertEquals(emptyMap(), old.mesonOptions)
        assertFalse(old.readOnly)

        val changed = old.copy(mesonOptions = mapOf("warning_level" to "3"), readOnly = true)
        val back = ProjectJson.decodeFromString(ProjectConfig.serializer(), ProjectJson.encodeToString(ProjectConfig.serializer(), changed))
        assertEquals(mapOf("warning_level" to "3"), back.mesonOptions)
        assertTrue(back.readOnly)
    }
}
