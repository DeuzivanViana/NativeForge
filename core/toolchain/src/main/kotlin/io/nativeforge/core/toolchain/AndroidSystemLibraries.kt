package io.nativeforge.core.toolchain

import java.io.File

/**
 * Libraries that are part of Android itself: every device has them, so an exported app does not
 * ship them. These are the NDK's stable system libraries at the minimum API level and above.
 */
object AndroidSystemLibraries {

    /** Link names (`-lEGL`), without the `lib` prefix and `.so` suffix. */
    val LINK_NAMES: Set<String> = setOf(
        "c", "m", "dl", "log", "z", "stdc++",
        "android", "jnigraphics", "nativewindow", "sync",
        "EGL", "GLESv1_CM", "GLESv2", "GLESv3", "vulkan",
        "OpenSLES", "OpenMAXAL", "aaudio", "amidi",
        "mediandk", "camera2ndk", "neuralnetworks", "binder_ndk", "icu",
    )

    /** File names and sonames (`libEGL.so`), as they appear in `DT_NEEDED` entries. */
    val FILE_NAMES: Set<String> = LINK_NAMES.mapTo(LinkedHashSet()) { "lib$it.so" }

    /**
     * System libraries that the toolchain folder also has as a Termux package of the same name
     * but with a versioned soname: Termux's zlib is `libz.so` with the soname `libz.so.1`, which
     * comes before Android's `libz.so` when linking. A program linked with it runs in the IDE but
     * not as an exported app, where only Android's copy exists, so `-lz` is linked against
     * Android's copy.
     */
    val SHADOWED_BY_TERMUX: Set<String> = setOf("z")

    /** Where the device keeps its own copies (`/system/lib64` for 64-bit ABIs). */
    fun directory(abi: Abi): File = File(if (abi.is64Bit) "/system/lib64" else "/system/lib")
}
