package io.nativeforge.buildlogic

import org.gradle.api.JavaVersion

/** Single source of truth for SDK levels and JVM targets used by every module. */
object NativeForgeConfig {
    const val COMPILE_SDK = 35
    const val MIN_SDK = 26

    /**
     * The IDE targets API 28 on purpose: from API 29 on, Android forbids executing
     * binaries that live in the app's writable data directory (W^X policy), which
     * would make an on-device clang toolchain impossible. Termux uses the same
     * approach. Exported apps do not execute downloaded binaries: their runtime
     * template is built for [EXPORTED_APP_TARGET_SDK], and each export replaces that
     * with the API level the user chose (`TargetSdk` in core/project).
     */
    const val IDE_TARGET_SDK = 28

    /**
     * Target of the IDE's `preview` build, which starts those binaries through the system's
     * linker instead (feature/exec). It becomes [IDE_TARGET_SDK] once it has proved itself on phones.
     */
    const val PREVIEW_TARGET_SDK = 36
    const val EXPORTED_APP_TARGET_SDK = 35

    val JAVA_VERSION = JavaVersion.VERSION_17
}
