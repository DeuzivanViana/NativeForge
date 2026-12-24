package io.nativeforge.core.project.model

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class AppPermissionTest {

    @Test
    fun `toggle adds and removes every name of a group`() {
        val custom = "android.permission.READ_CONTACTS"
        val on = AppPermission.toggle(listOf(custom), AppPermission.INTERNET, enabled = true)
        assertEquals(listOf(custom, "android.permission.INTERNET", "android.permission.ACCESS_NETWORK_STATE"), on)
        assertTrue(AppPermission.INTERNET.isIn(on))
        assertEquals(on, AppPermission.toggle(on, AppPermission.INTERNET, enabled = true), "no duplicates")

        val off = AppPermission.toggle(on, AppPermission.INTERNET, enabled = false)
        assertEquals(listOf(custom), off)
        assertFalse(AppPermission.INTERNET.isIn(off))
    }

    @Test
    fun `custom lists names no group covers`() {
        val current = listOf("android.permission.CAMERA", "android.permission.READ_CONTACTS", "android.permission.NFC")
        assertEquals(listOf("android.permission.READ_CONTACTS"), AppPermission.custom(current))
    }

    @Test
    fun `bluetooth group has the legacy and the Android 12 permissions and is asked at start`() {
        assertEquals(
            listOf(
                "android.permission.BLUETOOTH",
                "android.permission.BLUETOOTH_ADMIN",
                "android.permission.BLUETOOTH_SCAN",
                "android.permission.BLUETOOTH_CONNECT",
            ),
            AppPermission.BLUETOOTH.androidNames,
        )
        assertTrue(AppPermission.BLUETOOTH.runtime)
        assertEquals(emptyList(), AppPermission.custom(AppPermission.BLUETOOTH.androidNames))
    }

    @Test
    fun `storage groups do not overlap, so turning one off keeps the other`() {
        val both = AppPermission.toggle(AppPermission.STORAGE.androidNames, AppPermission.ALL_FILES, enabled = true)
        val withoutAllFiles = AppPermission.toggle(both, AppPermission.ALL_FILES, enabled = false)
        assertTrue(AppPermission.STORAGE.isIn(withoutAllFiles))
        assertFalse(AppPermission.ALL_FILES.isIn(withoutAllFiles))
        assertTrue(AppPermission.STORAGE.runtime)
        assertFalse(AppPermission.ALL_FILES.runtime, "All files access is a settings switch, not a dialog")
    }

    @Test
    fun `legacy storage permissions are not asked for where Android ignores them`() {
        val write = "android.permission.WRITE_EXTERNAL_STORAGE"
        val read = "android.permission.READ_EXTERNAL_STORAGE"
        assertFalse(AppPermission.isObsoleteOn(write, sdkInt = 29, targetSdk = 36))
        assertTrue(AppPermission.isObsoleteOn(write, sdkInt = 30, targetSdk = 36))
        assertFalse(AppPermission.isObsoleteOn(read, sdkInt = 32, targetSdk = 36))
        assertTrue(AppPermission.isObsoleteOn(read, sdkInt = 33, targetSdk = 36))
        assertFalse(AppPermission.isObsoleteOn("android.permission.CAMERA", sdkInt = 36, targetSdk = 36))
    }

    @Test
    fun `an app for an older API still asks for the storage permissions on new phones`() {
        val write = "android.permission.WRITE_EXTERNAL_STORAGE"
        val read = "android.permission.READ_EXTERNAL_STORAGE"
        assertFalse(AppPermission.isObsoleteOn(write, sdkInt = 36, targetSdk = 29))
        assertTrue(AppPermission.isObsoleteOn(write, sdkInt = 36, targetSdk = 30))
        assertFalse(AppPermission.isObsoleteOn(read, sdkInt = 36, targetSdk = 32))
        assertTrue(AppPermission.isObsoleteOn(read, sdkInt = 36, targetSdk = 33))
    }

    @Test
    fun `older project files without permissions still load`() {
        val json = """{"name":"game","export":{"appName":"Game","packageId":"com.example.game"}}"""
        val config = io.nativeforge.core.project.ProjectJson.decodeFromString(ProjectConfig.serializer(), json)
        assertEquals(emptyList(), config.export.permissions)
        assertEquals(TargetSdk.DEFAULT, config.export.targetSdk)
    }
}
