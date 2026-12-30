package io.nativeforge.core.export.studio

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.ExportSettings

/** The README.md of an exported Android Studio project. */
internal object StudioReadme {
    fun text(request: StudioExportRequest): String {
        val settings = request.settings
        val variant = if (settings.releaseBuild) "Release" else "Debug"
        val command = if (settings.format == ExportSettings.Format.AAB) "bundle$variant" else "assemble$variant"
        return """
            |# ${settings.appName}
            |
            |Exported from [NativeForge](https://github.com/DeuzivanViana/NativeForge) as an Android Studio project.
            |
            |## Build
            |
            |**Android Studio:** open this folder and press Run.
            |
            |**Terminal** (JDK 17 or newer and the Android SDK, with `ANDROID_HOME` set and its licenses accepted
            |with `sdkmanager --licenses`):
            |
            |```
            |./gradlew assembleDebug      # APKs to test
            |./gradlew assembleRelease    # optimized APKs
            |./gradlew bundleRelease      # app bundle for Google Play
            |```
            |
            |On Windows, use `gradlew.bat`. The export settings in NativeForge match `$command`.
            |
            |The APKs go to `app/build/outputs/apk/`: one each for arm64-v8a, armeabi-v7a and x86_64, and `universal` with all three.
            |The first build needs the internet: Gradle installs the NDK and CMake, and CMake downloads the project's
            |libraries, the same files NativeForge uses, and checks their SHA-256.
            |${notes(request)}
            |## Sign with your key
            |
            |Without a key, release builds are signed with this computer's debug key. To use yours, copy
            |`keystore.properties.example` to `keystore.properties` and fill it in. An app that is already installed or
            |published only accepts updates signed with the same key, which NativeForge saves in
            |Export > Android app > Signing key > Back up. Its default "device key" cannot leave the phone: use a key of your own.
            |
            |## What is where
            |
            || Folder | Content |
            || --- | --- |
            || `app/src/main/cpp/` | Your project, as it is in NativeForge |
            || `app/build.gradle.kts` | App id, version, target API, architectures |
            || `app/src/main/AndroidManifest.xml` | App name, permissions, orientation |
            || `app/src/main/assets/nativeforge/launch.json` | Program arguments, full screen, keep the screen on |
            || `nativeforge/project.cmake` | Libraries and compiler flags |
            || `runtime/` | The activities that run the program (zlib license, see `runtime/LICENSE`) |
            |
            |The program is compiled by the NDK's clang and not by the one on the phone, so its machine code is not
            |identical to an APK exported by NativeForge. Everything around it is the same.
            |
        """.trimMargin()
    }

    /** What only some projects need to know. */
    private fun notes(request: StudioExportRequest): String {
        val cmake = StudioGradle.newerCMake(request.project)
        return if (cmake == null) buildSystemNotes(request) else
            "This project needs CMake $cmake, which Gradle does not install by itself: run `sdkmanager \"cmake;$cmake\"`, or choose\n" +
                "it in Android Studio under SDK Manager > SDK Tools > CMake (with \"Show Package Details\").\n"
    }

    private fun buildSystemNotes(request: StudioExportRequest): String = when (request.project.config.buildSystem) {
        BuildSystemKind.MAKE, BuildSystemKind.NINJA ->
            "This project has its own build script, which needs a Unix shell: build it on Linux, macOS or, on Windows, inside WSL.\n"
        BuildSystemKind.MESON -> "This project is built with Meson, which comes along but needs Python 3 on the computer.\n"
        else -> ""
    }
}
