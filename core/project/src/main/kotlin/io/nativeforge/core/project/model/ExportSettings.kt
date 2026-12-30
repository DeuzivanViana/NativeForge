package io.nativeforge.core.project.model

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** Settings used when the project is exported as a standalone APK. */
@Serializable
data class ExportSettings(
    val appName: String,
    val packageId: String,
    val versionName: String = "1.0",
    val versionCode: Int = 1,
    val orientation: Orientation = Orientation.UNSPECIFIED,
    val abis: List<String> = emptyList(),
    /** Launcher icon: an image file relative to the project root, or null for the default icon. */
    val iconPath: String? = null,
    /** Scale the icon image to fill the whole icon shape (true) or fit it inside the safe zone (false). */
    val iconFill: Boolean = true,
    /** Hide the status and navigation bars while the program runs (graphical programs). */
    val immersive: Boolean = true,
    /** Keep the screen on while the program runs. */
    val keepScreenOn: Boolean = false,
    /** Copy the project's `assets/` folder into the APK, readable as `assets/<file>`. */
    val bundleAssets: Boolean = true,
    /** Optimized build (-O2) instead of a debug build (-O0 -g). */
    val releaseBuild: Boolean = true,
    /** APK to install or share, or an Android App Bundle for Google Play. */
    val format: Format = Format.APK,
    /** Id of a keystore saved in the IDE (see the app's signing keys), or null for the device key. */
    val signingKeyId: String? = null,
    /**
     * Android permissions the exported app declares (`<uses-permission>`), as full names such
     * as `android.permission.CAMERA`. See [AppPermission] for the ones the export screen offers.
     */
    val permissions: List<String> = emptyList(),
    /** API level the exported app targets, one of [TargetSdk.ALL]. */
    val targetSdk: Int = TargetSdk.DEFAULT,
) {
    @Serializable
    enum class Format(val displayName: String, val extension: String) {
        @SerialName("apk") APK("APK", "apk"),
        @SerialName("aab") AAB("App Bundle (AAB)", "aab"),
    }

    /** Screen orientation; [androidValue] is the `android:screenOrientation` enum value. */
    @Serializable
    enum class Orientation(val displayName: String, val androidValue: Int) {
        @SerialName("unspecified") UNSPECIFIED("Auto", -1),
        @SerialName("portrait") PORTRAIT("Portrait", 1),
        @SerialName("landscape") LANDSCAPE("Landscape", 0),
        @SerialName("sensor_portrait") SENSOR_PORTRAIT("Portrait (both ways)", 7),
        @SerialName("sensor_landscape") SENSOR_LANDSCAPE("Landscape (both ways)", 6),
        @SerialName("full_sensor") FULL_SENSOR("Any rotation", 10),
    }
}
