package io.nativeforge.core.project.model

import io.nativeforge.core.project.ProjectJson
import kotlin.test.Test
import kotlin.test.assertEquals

class ProjectTabWidthTest {
    private fun read(json: String) = ProjectJson.decodeFromString(ProjectConfig.serializer(), json)

    @Test
    fun `a project follows Settings until it has a width of its own`() {
        assertEquals(2, read("""{"name":"game"}""").tabWidthOr(2))
        assertEquals(4, read("""{"name":"game","tabWidth":4}""").tabWidthOr(2))
        val text = ProjectJson.encodeToString(ProjectConfig.serializer(), ProjectConfig(name = "game", tabWidth = 8))
        assertEquals(8, read(text).tabWidthOr(2))
    }

    @Test
    fun `a width that makes no sense is ignored`() {
        for (width in listOf(0, -4, 1000)) assertEquals(4, read("""{"name":"game","tabWidth":$width}""").tabWidthOr(4))
    }
}
