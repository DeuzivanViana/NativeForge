package io.nativeforge.core.export.studio

import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.ExportSettings.Orientation

/**
 * Puts the export settings into the runtime template's manifest, as
 * [io.nativeforge.core.export.axml.ManifestPatcher] does in its compiled form. The package,
 * version and target API are in `app/build.gradle.kts`.
 */
internal object StudioManifest {
    private const val LABEL = "android:label=\"NativeForge App\""
    private const val ORIENTATION = "android:screenOrientation=\"unspecified\""
    private const val APPLICATION = "    <application\n"

    /** The hosts that a program's screen orientation applies to; the runtime library declares them. */
    private val HOSTS = listOf("NativeProgramActivity", "SdlProgramActivity", "Sdl2ProgramActivity")

    fun fill(manifest: String, settings: ExportSettings): String {
        val orientation = "android:screenOrientation=\"${attribute(settings.orientation)}\""
        listOf(LABEL, ORIENTATION, APPLICATION).forEach { require(it in manifest) { "The Android Studio template's manifest has no $it" } }
        var text = manifest.replace(LABEL, "android:label=\"${escape(settings.appName)}\"").replace(ORIENTATION, orientation)
        HOSTS.forEach { host ->
            val name = "android:name=\"io.nativeforge.feature.runner.$host\"\n"
            require(name in text) { "The Android Studio template's manifest has no $host" }
            text = text.replace(name, "$name            $orientation\n            tools:replace=\"android:screenOrientation\"\n")
        }
        val permissions = settings.permissions.distinct().joinToString("") { "    <uses-permission android:name=\"${escape(it)}\" />\n" }
        return text.replaceFirst(APPLICATION, (if (permissions.isEmpty()) "" else permissions + "\n") + APPLICATION)
    }

    private fun attribute(orientation: Orientation): String = when (orientation) {
        Orientation.UNSPECIFIED -> "unspecified"
        Orientation.PORTRAIT -> "portrait"
        Orientation.LANDSCAPE -> "landscape"
        Orientation.SENSOR_PORTRAIT -> "sensorPortrait"
        Orientation.SENSOR_LANDSCAPE -> "sensorLandscape"
        Orientation.FULL_SENSOR -> "fullSensor"
    }

    /** [value] as an XML attribute that the resource compiler takes literally: no `@reference`, `?attribute` or `\n`. */
    fun escape(value: String): String {
        val literal = value.replace("\\", "\\\\").let { if (it.startsWith("@") || it.startsWith("?")) "\\$it" else it }
        return literal.replace("&", "&amp;").replace("<", "&lt;").replace("\"", "&quot;")
    }
}
