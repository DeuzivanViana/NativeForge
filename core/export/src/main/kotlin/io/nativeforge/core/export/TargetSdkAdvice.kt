package io.nativeforge.core.export

import io.nativeforge.core.project.model.AppPermission
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.model.TargetSdk

/**
 * What the chosen [ExportSettings.targetSdk] means for this app, worth knowing before exporting.
 * None of it stops an export; the export screen words each one.
 */
enum class TargetSdkAdvice {
    /** The bundle is for Google Play, which refuses this API level. */
    PLAY_REJECTS_BUNDLE,

    /** The APK installs directly, but Google Play would refuse it. */
    NOT_FOR_PLAY,

    /** Phones may say that the app was built for an older version of Android when installing it. */
    OLD_APP_WARNING,

    /** With the Shared storage permission alone, Android 11 and newer hide other apps' documents. */
    STORAGE_LIMITED,

    /** Android 15 and newer draw the program behind the status and navigation bars it keeps. */
    DRAWS_BEHIND_BARS,

    /** Android 16 replaced BODY_SENSORS with `android.permission.health.*`. */
    BODY_SENSORS_REPLACED,
    ;

    companion object {
        /** Play Protect warns about apps more than two levels behind the phone; the newest Android is API 37. */
        private const val PLAY_PROTECT_MINIMUM = 35
        private const val SCOPED_STORAGE = 30
        private const val EDGE_TO_EDGE = 35
        private const val HEALTH_PERMISSIONS = 36
        private const val BODY_SENSORS = "android.permission.BODY_SENSORS"

        fun of(settings: ExportSettings, runtime: RuntimeKind): List<TargetSdkAdvice> = buildList {
            val target = settings.targetSdk
            val permissions = settings.permissions
            if (target < TargetSdk.PLAY_MINIMUM) {
                add(if (settings.format == ExportSettings.Format.AAB) PLAY_REJECTS_BUNDLE else NOT_FOR_PLAY)
            }
            if (target < PLAY_PROTECT_MINIMUM) add(OLD_APP_WARNING)
            if (target >= SCOPED_STORAGE && AppPermission.STORAGE.isIn(permissions) && !AppPermission.ALL_FILES.isIn(permissions)) {
                add(STORAGE_LIMITED)
            }
            // The console keeps clear of the bars itself (TerminalPane).
            if (target >= EDGE_TO_EDGE && runtime != RuntimeKind.CONSOLE && !settings.immersive) add(DRAWS_BEHIND_BARS)
            if (target >= HEALTH_PERMISSIONS && BODY_SENSORS in permissions) add(BODY_SENSORS_REPLACED)
        }
    }
}
