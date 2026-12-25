package io.nativeforge.core.toolchain

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.process.ExecPolicy
import java.io.File

/**
 * LLVM/clang toolchain installed from Termux packages into [layout].
 *
 * Termux binaries contain the hard-coded prefix `/data/data/com.termux/files/usr`.
 * Instead of patching ELF files, we pass the sysroot explicitly and point
 * `LD_LIBRARY_PATH` at our prefix so the dynamic loader finds the toolchain's
 * own shared libraries.
 */
class ClangToolchain(
    private val layout: ToolchainLayout,
    override val abi: Abi,
    override val apiLevel: Int = DEFAULT_API_LEVEL,
    /** Where Android keeps its own libraries; replaced in tests. */
    private val systemLibraries: File = AndroidSystemLibraries.directory(abi),
    override val execPolicy: ExecPolicy = ExecPolicy.Direct,
    /** Where Android put the app's own native libraries (see [SpawnLibrary]). */
    private val nativeLibraries: File? = null,
) : Toolchain {

    override val cCompiler: File get() = File(layout.binDir, "clang")
    override val cxxCompiler: File get() = File(layout.binDir, "clang++")
    override val cmake: File get() = File(layout.binDir, "cmake")
    override val ninja: File get() = File(layout.binDir, "ninja")
    override val make: File get() = File(layout.binDir, "make")
    override val shell: File get() = File("/system/bin/sh")

    private val ccache = File(layout.binDir, "ccache")
    private val ccacheCheck =
        CompilerCacheCheck(ccache, File(layout.prefix, "libexec/nativeforge/ccache-check.txt"), layout.tmpDir, execPolicy)

    /** Termux's `ccache` package, when the user installed it and it runs on this device. */
    override val compilerCache: File? get() = ccache.takeIf { it.isFile && !ccacheCheck.isBroken }

    override val warnings: List<String>
        get() = if (ccache.isFile && ccacheCheck.isBroken) listOf(CCACHE_BROKEN) else emptyList()

    override val supportsSplitDwarf: Boolean get() = true

    /** `ld.lld` comes with the `lld` package of [REQUIRED_PACKAGES]. */
    private val hasLld: Boolean get() = File(layout.binDir, "ld.lld").exists()

    override val supportsThinLto: Boolean get() = hasLld

    /**
     * clang reads `<driver>.cfg` next to its binary. Writing the sysroot there means
     * `clang` works even when Makefiles, build.ninja files or CMake projects replace
     * CFLAGS/LDFLAGS: Termux's built-in sysroot path does not exist in this app.
     */
    override fun prepare() {
        runCatching { SpawnLibrary.update(layout.libDir, nativeLibraries) }
        if (!cCompiler.exists()) return
        // ninja, make and cmake call Termux's /data/data/com.termux/.../bin/sh (see TermuxShellPatch).
        runCatching { TermuxShellPatch.patchDirectory(layout.binDir, File(layout.prefix, "libexec/nativeforge/shell-patch.txt")) }
        // Scripts whose #! line was relocated to our prefix look for sh there.
        runCatching {
            val sh = File(layout.binDir, "sh").toPath()
            if (!java.nio.file.Files.exists(sh, java.nio.file.LinkOption.NOFOLLOW_LINKS)) {
                java.nio.file.Files.createSymbolicLink(sh, java.nio.file.Paths.get(shell.path))
            }
        }
        val config = (driverFlags() + "-Wno-unused-command-line-argument").joinToString("\n", postfix = "\n")
        listOf("clang.cfg", "clang++.cfg", "cc.cfg", "c++.cfg").forEach { name ->
            SafeFiles.writeTextIfChanged(File(layout.binDir, name), config)
        }
        // A full disk, for example: ccache then stays in use, as without the check.
        runCatching { ccacheCheck.check(cCompiler, environment()) }
    }

    private fun driverFlags(): List<String> = listOf(
        "--target=${abi.targetTriple}$apiLevel",
        "--sysroot=${layout.sysroot.path}",
        "-L${layout.libDir.path}",
        "-Wl,-rpath,${layout.libDir.path}",
    )

    override fun environment(): Map<String, String> = mapOf(
        "PREFIX" to layout.prefix.path,
        "HOME" to layout.homeDir.path,
        "TMPDIR" to layout.tmpDir.path,
        "PATH" to "${layout.binDir.path}:/system/bin",
        "LD_LIBRARY_PATH" to layout.libDir.path,
        "LANG" to "en_US.UTF-8",
        "TERM" to "xterm-256color",
        "PKG_CONFIG_PATH" to File(layout.libDir, "pkgconfig").path,
        // Termux packages have Termux's prefix compiled in; point them at ours.
        "TERMINFO" to File(layout.prefix, "share/terminfo").path,
        "INPUTRC" to File(layout.prefix, "etc/inputrc").path,
        "SSL_CERT_FILE" to File(layout.prefix, "etc/tls/cert.pem").path,
        "CURL_CA_BUNDLE" to File(layout.prefix, "etc/tls/cert.pem").path,
        "GIT_EXEC_PATH" to File(layout.prefix, "libexec/git-core").path,
        "GIT_TEMPLATE_DIR" to File(layout.prefix, "share/git-core/templates").path,
        "TERMUX_PREFIX" to layout.prefix.path,
        // Tool output read by NativeForge stays plain; CMake builds turn colors on (CompilerFlags).
        "CLICOLOR_FORCE" to "0",
        // Termux's Python: a program that embeds it (Cython's --embed) does not live in the
        // prefix, so it would look for the standard library under Termux's own path.
        "PYTHONHOME" to layout.prefix.path,
        // ccache (when installed): a bounded cache in the app's home. Precompiled headers and
        // __DATE__/__TIME__ would otherwise make every compile that uses them a miss.
        "CCACHE_DIR" to File(layout.homeDir, ".cache/ccache").path,
        "CCACHE_MAXSIZE" to CCACHE_MAX_SIZE,
        "CCACHE_SLOPPINESS" to "pch_defines,time_macros",
        "CCACHE_TEMPDIR" to layout.tmpDir.path,
    )

    /** [environment] with the system copies of libraries that Termux shadows preloaded (see [LibraryConflicts]). */
    override fun programEnvironment(needed: Collection<String>): Map<String, String> =
        LibraryConflicts(layout.libDir, systemLibraries).environment(environment(), needed)

    override fun baseCompileFlags(): List<String> = listOf(
        "--target=${abi.targetTriple}$apiLevel",
        "--sysroot=${layout.sysroot.path}",
        // No -fdiagnostics-color: clang colors only on a terminal unless a build asks for it
        // (CompilerFlags.COLOR_DIAGNOSTICS), so Makefiles that read its output still get plain text.
    )

    override fun baseLinkFlags(): List<String> = buildList {
        add("--target=${abi.targetTriple}$apiLevel")
        add("--sysroot=${layout.sysroot.path}")
        add("-L${layout.libDir.path}")
        add("-Wl,-rpath,${layout.libDir.path}")
        // lld links on several threads and does ThinLTO itself; say so even if clang's default changes.
        if (hasLld) add("-fuse-ld=lld")
    }

    override fun runtimeLibraries(): List<File> = listOf(File(layout.libDir, "libc++_shared.so"))

    override fun missingComponents(): List<String> =
        listOf(cCompiler, cxxCompiler, cmake, ninja)
            .filterNot { it.exists() }
            .map { it.name }

    companion object {
        const val DEFAULT_API_LEVEL = 24

        /** Upper bound of the ccache folder; ccache evicts the oldest entries beyond it. */
        const val CCACHE_MAX_SIZE = "512M"

        internal const val CCACHE_BROKEN =
            "Note: ccache does not run on this device, so files are compiled without its cache."

        /** Termux packages that make up a complete toolchain (names as in the Termux main repository). */
        val REQUIRED_PACKAGES = listOf("clang", "lld", "cmake", "ninja", "make", "pkg-config", "ndk-sysroot", "libc++", "ccache")
    }
}
