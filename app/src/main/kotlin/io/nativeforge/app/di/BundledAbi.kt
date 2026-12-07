package io.nativeforge.app.di

import io.nativeforge.app.BuildConfig
import io.nativeforge.core.toolchain.Abi

/**
 * The ABI this APK was built for (one APK per architecture, see `IdeAbi` in build-logic): its
 * native libraries and bundled packages exist for this ABI only, and the process runs as it.
 * `Build.SUPPORTED_ABIS` is not enough: an armeabi-v7a APK on a 64-bit phone runs as a 32-bit
 * process while that list starts with arm64-v8a.
 */
internal fun bundledAbi(): Abi =
    Abi.fromAndroidName(BuildConfig.ABI) ?: error("Unknown ABI ${BuildConfig.ABI} in BuildConfig")
