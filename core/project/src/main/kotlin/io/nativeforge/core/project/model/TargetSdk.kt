package io.nativeforge.core.project.model

/**
 * Android API levels an exported app can target (`targetSdkVersion`): the Android version whose
 * rules the app follows. Newer phones run it either way. It is not the oldest Android the app
 * runs on, which is always the runtime template's `minSdkVersion`.
 */
object TargetSdk {
    /** Last level with the classic storage model without an opt-out; older ones bring nothing more. */
    const val MIN = 28

    /**
     * Newest level the runtime template is ready for. API 37 ignores the chosen orientation on
     * tablets and puts the local network behind a permission, which the template does not handle.
     */
    const val MAX = 36

    /** What Google Play asks of new apps and updates since August 31, 2026. */
    const val PLAY_MINIMUM = 36

    const val DEFAULT = PLAY_MINIMUM

    /** Newest first, as the export screen lists them. */
    val ALL: List<Int> = (MIN..MAX).reversed().toList()

    /** Android version of an API level in [ALL], such as "12L". */
    fun androidVersion(api: Int): String = when (api) {
        28 -> "9"
        29 -> "10"
        30 -> "11"
        31 -> "12"
        32 -> "12L"
        else -> (api - 20).toString()
    }
}
