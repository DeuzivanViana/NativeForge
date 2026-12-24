package io.nativeforge.buildlogic

import org.gradle.api.JavaVersion

/** Single source of truth for SDK levels and JVM targets used by every module. */
object NativeForgeConfig {
    const val COMPILE_SDK = 35
    const val MIN_SDK = 26

    /**
     * From API 29 on, Android forbids executing binaries that live in the app's writable data
     * directory (W^X policy), such as clang and the user's programs. The IDE starts them through
     * the system's linker instead (feature/exec).
     */
    const val IDE_TARGET_SDK = 36

    /**
     * What the runtime template is built for; each export replaces it with the API level the
     * user chose (`TargetSdk` in core/project).
     */
    const val EXPORTED_APP_TARGET_SDK = 35

    val JAVA_VERSION = JavaVersion.VERSION_17
}
