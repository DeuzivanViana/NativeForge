package io.nativeforge.core.remote

import io.nativeforge.core.project.model.ProjectIcon
import kotlin.test.Test
import kotlin.test.assertEquals

class ProjectIconsTest {
    @Test
    fun `the browser has a drawing for every project icon`() {
        val js = checkNotNull(javaClass.getResource("/io/nativeforge/core/remote/web/js/icons.js")).readText()
        val drawn = Regex("^ {2}([a-z_]+): '", RegexOption.MULTILINE).findAll(js).map { it.groupValues[1] }.toSet()
        assertEquals(ProjectIcon.entries.filter { it != ProjectIcon.INITIALS }.map { it.id }.toSet(), drawn)
    }
}
