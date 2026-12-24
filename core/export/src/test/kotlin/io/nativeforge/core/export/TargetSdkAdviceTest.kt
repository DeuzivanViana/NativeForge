package io.nativeforge.core.export

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.model.TargetSdk
import kotlin.test.Test
import kotlin.test.assertEquals

class TargetSdkAdviceTest {
    private val settings = ExportSettings(appName = "Game", packageId = "com.example.game")

    private fun advice(settings: ExportSettings, runtime: RuntimeKind = RuntimeKind.SDL3) = TargetSdkAdvice.of(settings, runtime)

    @Test
    fun `a new project has nothing to warn about`() {
        assertEquals(TargetSdk.DEFAULT, settings.targetSdk)
        for (format in ExportSettings.Format.entries) assertEquals(emptyList(), advice(settings.copy(format = format)))
    }

    @Test
    fun `an API below Google Play's minimum matters most for a bundle`() {
        assertEquals(listOf(TargetSdkAdvice.PLAY_REJECTS_BUNDLE), advice(settings.copy(targetSdk = 35, format = ExportSettings.Format.AAB)))
        assertEquals(listOf(TargetSdkAdvice.NOT_FOR_PLAY), advice(settings.copy(targetSdk = 35)))
    }

    @Test
    fun `old APIs also bring the phone's own warning`() {
        assertEquals(listOf(TargetSdkAdvice.NOT_FOR_PLAY), advice(settings.copy(targetSdk = 35)))
        assertEquals(listOf(TargetSdkAdvice.NOT_FOR_PLAY, TargetSdkAdvice.OLD_APP_WARNING), advice(settings.copy(targetSdk = 34)))
    }

    @Test
    fun `shared storage is limited from API 30 on unless all files access is on`() {
        val storage = settings.copy(permissions = AppPermission.STORAGE.androidNames)
        assertEquals(listOf(TargetSdkAdvice.STORAGE_LIMITED), advice(storage))
        assertEquals(true, TargetSdkAdvice.STORAGE_LIMITED in advice(storage.copy(targetSdk = 30)))
        assertEquals(false, TargetSdkAdvice.STORAGE_LIMITED in advice(storage.copy(targetSdk = 29)))
        assertEquals(emptyList(), advice(storage.copy(permissions = storage.permissions + AppPermission.ALL_FILES.androidNames)))
    }

    @Test
    fun `graphical programs that keep the system bars draw behind them from API 35 on`() {
        val bars = settings.copy(immersive = false)
        assertEquals(listOf(TargetSdkAdvice.DRAWS_BEHIND_BARS), advice(bars))
        assertEquals(true, TargetSdkAdvice.DRAWS_BEHIND_BARS in advice(bars.copy(targetSdk = 35)))
        assertEquals(false, TargetSdkAdvice.DRAWS_BEHIND_BARS in advice(bars.copy(targetSdk = 34)))
        assertEquals(emptyList(), advice(bars, RuntimeKind.CONSOLE), "the terminal keeps clear of the bars itself")
    }

    @Test
    fun `body sensors need another permission from API 36 on`() {
        val sensors = settings.copy(permissions = listOf("android.permission.BODY_SENSORS"))
        assertEquals(listOf(TargetSdkAdvice.BODY_SENSORS_REPLACED), advice(sensors))
        assertEquals(listOf(TargetSdkAdvice.NOT_FOR_PLAY), advice(sensors.copy(targetSdk = 35)))
    }
}
