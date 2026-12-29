package io.nativeforge.core.project.model

import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class BuildJobsConfigTest {
    @Test
    fun `older files choose the number of jobs automatically`() {
        assertNull(Json.decodeFromString<ProjectConfig>("""{"name":"old"}""").ownBuildJobs)
    }

    @Test
    fun `the number survives saving`() {
        val config = ProjectConfig(name = "p", buildJobs = 6)
        assertEquals(6, Json.decodeFromString<ProjectConfig>(Json.encodeToString(config)).ownBuildJobs)
    }

    @Test
    fun `a hand-edited number that makes no sense is ignored`() {
        assertNull(ProjectConfig(name = "p", buildJobs = 0).ownBuildJobs)
        assertNull(ProjectConfig(name = "p", buildJobs = -2).ownBuildJobs)
    }
}
