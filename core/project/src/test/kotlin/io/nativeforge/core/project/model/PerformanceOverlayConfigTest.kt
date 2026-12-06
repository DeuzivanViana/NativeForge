package io.nativeforge.core.project.model

import io.nativeforge.core.project.ProjectJson
import io.nativeforge.core.project.runtime.LaunchSpec
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class PerformanceOverlayConfigTest {

    @Test
    fun `older project files load with the overlay off and the setting round-trips`() {
        val old = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"game","runtime":"sdl3"}""")
        assertFalse(old.performanceOverlay)

        val on = old.copy(performanceOverlay = true)
        val text = ProjectJson.encodeToString(ProjectConfig.serializer(), on)
        assertTrue(ProjectJson.decodeFromString(ProjectConfig.serializer(), text).performanceOverlay)
    }

    @Test
    fun `launch specs default to no overlay, as exported apps write them`() {
        val spec = ProjectJson.decodeFromString(LaunchSpec.serializer(), """{"runtime":"native_activity","program":"libmain.so"}""")
        assertFalse(spec.performanceOverlay)
        val streamed = spec.copy(performanceOverlay = true)
        assertEquals(streamed, ProjectJson.decodeFromString(LaunchSpec.serializer(), ProjectJson.encodeToString(LaunchSpec.serializer(), streamed)))
    }
}
