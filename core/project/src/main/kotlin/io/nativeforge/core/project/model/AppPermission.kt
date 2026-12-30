package io.nativeforge.core.project.model

private const val READ_EXTERNAL_STORAGE = "android.permission.READ_EXTERNAL_STORAGE"
private const val WRITE_EXTERNAL_STORAGE = "android.permission.WRITE_EXTERNAL_STORAGE"

/**
 * Permissions the export screen offers, each a group of Android permission names.
 * [runtime] ones are "dangerous": the exported app asks the user for them when it starts.
 */
enum class AppPermission(
    val displayName: String,
    val description: String,
    val androidNames: List<String>,
    val runtime: Boolean = false,
) {
    INTERNET("Internet", "Network sockets, HTTP and online games", listOf("android.permission.INTERNET", "android.permission.ACCESS_NETWORK_STATE")),
    CAMERA("Camera", "Take pictures or read the camera stream", listOf("android.permission.CAMERA"), runtime = true),
    MICROPHONE("Microphone", "Record audio (SDL audio capture, voice)", listOf("android.permission.RECORD_AUDIO"), runtime = true),
    LOCATION("Location", "GPS and network location", listOf("android.permission.ACCESS_FINE_LOCATION", "android.permission.ACCESS_COARSE_LOCATION"), runtime = true),
    VIBRATE("Vibration", "Vibrate the phone or rumble (SDL haptics)", listOf("android.permission.VIBRATE")),
    SENSORS("Fast motion sensors", "Accelerometer and gyroscope above 200 Hz (Android 12+)", listOf("android.permission.HIGH_SAMPLING_RATE_SENSORS")),
    WAKE_LOCK("Wake lock", "Keep the CPU running while the screen is off", listOf("android.permission.WAKE_LOCK")),
    NFC("NFC", "Read NFC tags and contactless cards", listOf("android.permission.NFC")),
    NOTIFICATIONS("Notifications", "Show notifications (asked for on Android 13 and newer)", listOf("android.permission.POST_NOTIFICATIONS"), runtime = true),
    BIOMETRIC("Fingerprint and face", "Ask the owner to unlock something (USE_BIOMETRIC)", listOf("android.permission.USE_BIOMETRIC")),
    BLUETOOTH(
        "Bluetooth",
        "Scan for and connect to nearby Bluetooth devices (scanning also needs Location)",
        listOf(
            "android.permission.BLUETOOTH",
            "android.permission.BLUETOOTH_ADMIN",
            "android.permission.BLUETOOTH_SCAN",
            "android.permission.BLUETOOTH_CONNECT",
        ),
        runtime = true,
    ),
    STORAGE(
        "Shared storage",
        "Read and write files in Documents, Download and other shared folders (needed up to Android 10)",
        listOf(READ_EXTERNAL_STORAGE, WRITE_EXTERNAL_STORAGE),
        runtime = true,
    ),
    ALL_FILES(
        "All files access",
        "See and change every file in shared storage, as file managers do (the user turns it on in the system settings)",
        listOf("android.permission.MANAGE_EXTERNAL_STORAGE"),
    ),
    INSTALL_PACKAGES(
        "Install apps",
        "Open the system's installer with an APK (the user allows it once in the system settings)",
        listOf("android.permission.REQUEST_INSTALL_PACKAGES"),
    ),
    INSTALLED_APPS(
        "Installed apps",
        "List every app on the phone and ask the user to uninstall one (Google Play only accepts this from some kinds of app)",
        listOf("android.permission.QUERY_ALL_PACKAGES", "android.permission.REQUEST_DELETE_PACKAGES"),
    ),
    ;

    fun isIn(permissions: Collection<String>): Boolean = permissions.containsAll(androidNames)

    companion object {
        /**
         * True when asking for [permission] at start on Android [sdkInt] is pointless for an app that
         * targets [targetSdk]: WRITE_EXTERNAL_STORAGE grants nothing from Android 11 on to apps for
         * API 30 or newer, and READ_EXTERNAL_STORAGE is refused without a dialog from Android 13 on
         * to apps for API 33 or newer.
         */
        fun isObsoleteOn(permission: String, sdkInt: Int, targetSdk: Int): Boolean = when (permission) {
            WRITE_EXTERNAL_STORAGE -> minOf(sdkInt, targetSdk) >= 30
            READ_EXTERNAL_STORAGE -> minOf(sdkInt, targetSdk) >= 33
            else -> false
        }

        /** Adds or removes [permission]'s names in [current], keeping order and other entries. */
        fun toggle(current: List<String>, permission: AppPermission, enabled: Boolean): List<String> =
            if (enabled) (current + permission.androidNames).distinct() else current - permission.androidNames.toSet()

        /** Entries of [current] that no [AppPermission] covers (typed in by the user). */
        fun custom(current: List<String>): List<String> {
            val known = entries.flatMap { it.androidNames }.toSet()
            return current.filter { it !in known }
        }
    }
}
