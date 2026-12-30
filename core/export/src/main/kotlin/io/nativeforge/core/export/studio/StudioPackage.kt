package io.nativeforge.core.export.studio

/** An archive of a bundled library, for one architecture. */
data class StudioArchive(
    /** Path below `app/bundled-packages/` in NativeForge's repository, such as `aarch64/sdl3-3.4.22.tar.xz`. */
    val path: String,
    val sha256: String,
)

/**
 * A library of an exported Android Studio project. CMake downloads its archive while it
 * configures, so the exported zip stays small and builds for every architecture, not only
 * the one of the phone it was exported on. Folders and files are relative to the archive.
 */
data class StudioPackage(
    val name: String,
    val version: String,
    /** By Debian architecture name (`aarch64`, `arm`, `x86_64`), or only `all`. */
    val archives: Map<String, StudioArchive>,
    val includeDirs: List<String> = emptyList(),
    val libDirs: List<String> = emptyList(),
    val linkLibraries: List<String> = emptyList(),
    val compileFlags: List<String> = emptyList(),
    val linkFlags: List<String> = emptyList(),
    /** Shared libraries the app loads before the program, in order. */
    val runtimeLibraries: List<String> = emptyList(),
    /** Arguments of the Slint compiler, with NativeForge's placeholders, for the package that brings it. */
    val slintArguments: List<String> = emptyList(),
)
