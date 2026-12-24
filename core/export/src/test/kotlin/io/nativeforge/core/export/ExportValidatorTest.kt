package io.nativeforge.core.export

import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.TargetSdk
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class ExportValidatorTest {
    private val valid = ExportSettings(appName = "Game", packageId = "com.example.game")

    @Test
    fun `accepts dotted permission names`() {
        val settings = valid.copy(permissions = listOf("android.permission.CAMERA", "com.example.game.MY_PERMISSION"))
        assertTrue(ExportValidator.validate(settings).isEmpty())
    }

    @Test
    fun `rejects malformed permission names`() {
        val problems = ExportValidator.validate(valid.copy(permissions = listOf("CAMERA", "android.permission.CAMERA", "bad name.x")))
        assertEquals(listOf("\"CAMERA\" is not a valid permission name", "\"bad name.x\" is not a valid permission name"), problems)
    }

    @Test
    fun `version names cannot carry paths or control characters into the output file name`() {
        assertTrue(ExportValidator.validate(valid.copy(versionName = "1.2.3-beta+4")).isEmpty())
        for (bad in listOf("1.0/../../x", "..", "1\\0", "1.0\n", "9".repeat(65))) {
            assertEquals(1, ExportValidator.validate(valid.copy(versionName = bad)).size, bad)
        }
    }

    @Test
    fun `only the target APIs the export screen offers are accepted`() {
        for (api in TargetSdk.ALL) assertTrue(ExportValidator.validate(valid.copy(targetSdk = api)).isEmpty(), "$api")
        for (api in listOf(0, 27, 37)) {
            assertEquals(listOf("Target API must be between 28 and 36"), ExportValidator.validate(valid.copy(targetSdk = api)))
        }
    }

    @Test
    fun `app names stay one short line`() {
        assertTrue(ExportValidator.validate(valid.copy(appName = "Jogo da Cobrinha 2")).isEmpty())
        assertEquals(1, ExportValidator.validate(valid.copy(appName = "Game\nline")).size)
        assertEquals(1, ExportValidator.validate(valid.copy(appName = "x".repeat(101))).size)
    }
}
