package io.nativeforge.core.packages.model

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
enum class ArchiveFormat {
    @SerialName("deb") DEB,
    @SerialName("tar.xz") TAR_XZ,
    @SerialName("tar.gz") TAR_GZ,
    @SerialName("zip") ZIP,
}

/** Where a package's files are installed. */
@Serializable
enum class InstallTarget {
    /** Shared Termux-compatible prefix (`<files>/usr`): toolchain and console libraries. */
    @SerialName("prefix") PREFIX,

    /** Isolated directory per package (`<files>/android-libs/<name>`): Android-targeted libraries. */
    @SerialName("isolated") ISOLATED,
}

/** Build metadata for Android-targeted libraries. Paths are relative to the package's install root. */
@Serializable
data class BuildMetadata(
    val includeDirs: List<String> = listOf("include"),
    val libDirs: List<String> = listOf("lib"),
    val linkLibraries: List<String> = emptyList(),
    val compileFlags: List<String> = emptyList(),
    val linkFlags: List<String> = emptyList(),
    /** Shared libraries to preload/bundle, relative to the install root, in load order. */
    val runtimeLibraries: List<String> = emptyList(),
    /** Code generators the built-in build runs before compiling (for example the Slint compiler). */
    val generators: List<GeneratorMetadata> = emptyList(),
    /**
     * Programs the package provides to build systems, by name, relative to the install root:
     * `"meson": "share/meson/meson.py"`. Python scripts run with the toolchain's Python.
     */
    val tools: Map<String, String> = emptyMap(),
)

/**
 * A code generator shipped in a package, run for every project file ending in `.<inputExtension>`.
 * [program] is relative to the install root; see [io.nativeforge.core.toolchain.CodeGenerator] for
 * the placeholders in [arguments] and [output].
 */
@Serializable
data class GeneratorMetadata(
    val inputExtension: String,
    val program: String,
    val arguments: List<String> = listOf("{input}", "-o", "{output}"),
    val output: String = "{name}.h",
)

/** A package as described by a source index. */
@Serializable
data class PackageInfo(
    val name: String,
    val version: String,
    val description: String = "",
    /** Debian architecture name (`aarch64`, `arm`, ...) or `all`. */
    val architecture: String,
    /** Debian-style dependency clauses, e.g. `libc++`, `zlib (>= 1.3)`, `a | b`. */
    val depends: List<String> = emptyList(),
    /** Virtual package names this package satisfies. */
    val provides: List<String> = emptyList(),
    val downloadUrl: String,
    val sha256: String? = null,
    val sizeBytes: Long? = null,
    val format: ArchiveFormat,
    val target: InstallTarget,
    val build: BuildMetadata = BuildMetadata(),
    /** Id of the [io.nativeforge.core.packages.source.PackageSource] that published it. */
    val sourceId: String = "",
    /** Archive path prefix stripped on extraction (e.g. the Termux prefix inside .deb files). */
    val stripPrefix: String = "",
) {
    companion object {
        private val VALID_NAME = Regex("[A-Za-z0-9][A-Za-z0-9._+-]*")

        /**
         * Whether [name] is a plain name such as `libc++` or `python3.14`. An isolated package is
         * installed into (and later deleted from) a folder of that name, so an index must not be
         * able to say `../../home`.
         */
        fun isValidName(name: String): Boolean = VALID_NAME.matches(name)
    }
}

/** A package recorded in the local database after installation. */
@Serializable
data class InstalledPackage(
    val info: PackageInfo,
    /** Absolute install root. */
    val root: String,
    /** Installed files relative to [root], used for clean uninstallation. */
    val files: List<String>,
    val installedAtMillis: Long,
)
