package io.nativeforge.core.project.model

import io.nativeforge.core.project.ProjectJson
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class ReadOnlyModeTest {

    @Test
    fun `older project files are editable`() {
        val old = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"game"}""")
        assertFalse(old.readOnly)
    }

    @Test
    fun `read-only is written to nativeforge json and read back`() {
        val text = ProjectJson.encodeToString(ProjectConfig.serializer(), ProjectConfig(name = "game", readOnly = true))
        assertTrue("\"readOnly\": true" in text, text)
        assertTrue(ProjectJson.decodeFromString(ProjectConfig.serializer(), text).readOnly)
    }

    @Test
    fun `a hand-written flag turns the mode on`() {
        val config = ProjectJson.decodeFromString(ProjectConfig.serializer(), """{"name":"game","readOnly":true}""")
        assertTrue(config.readOnly)
    }
}
