package io.nativeforge.core.toolchain

import io.nativeforge.core.common.process.ExecPolicy
import java.io.File

/** A C/C++ toolchain capable of building programs on the device. */
interface Toolchain {
    val abi: Abi

    /** Minimum Android API level programs are compiled for. */
    val apiLevel: Int

    val cCompiler: File
    val cxxCompiler: File
    val cmake: File

    /** CTest, which runs a CMake project's tests (part of Termux's cmake package). */
    val ctest: File get() = File(cmake.parentFile, "ctest")
    val ninja: File
    val make: File

    /** Python 3 from Termux's `python` package, which runs Meson and Cython. */
    val python: File get() = File(cmake.parentFile, "python3")

    /** pkg-config, which Meson's `dependency()` asks for libraries. */
    val pkgConfig: File get() = File(cmake.parentFile, "pkg-config")

    /** clangd language server (part of Termux's clang package), for completion and diagnostics. */
    val clangd: File get() = File(cCompiler.parentFile, "clangd")

    /** clang-format, used by the editor's "Format document". */
    val clangFormat: File get() = File(cCompiler.parentFile, "clang-format")

    /** POSIX shell used to run Makefile recipes. */
    val shell: File

    /** Compile jobs of a project that sets no number itself: cores, limited by free memory (see [BuildParallelism]). */
    val parallelJobs: Int get() = BuildParallelism.jobs()

    /** Cores of the device: more jobs than this only cost memory. */
    val cores: Int get() = Runtime.getRuntime().availableProcessors()

    /** ccache, when installed. Compile commands then run through it (see the build systems). */
    val compilerCache: File? get() = null

    /** True when objects are ELF and `-gsplit-dwarf` works: debug info stays out of the link. */
    val supportsSplitDwarf: Boolean get() = false

    /** True when the linker is lld, which does ThinLTO without a plugin. */
    val supportsThinLto: Boolean get() = false

    /**
     * Prepares the toolchain before a build (for example writing compiler config files),
     * so that tools invoked by third-party build scripts find the sysroot on their own.
     */
    fun prepare() {}

    /** What [prepare] found that the user should know about, one line each; the build goes on. */
    val warnings: List<String> get() = emptyList()

    /** How this toolchain's tools, and the programs built with it, are started. */
    val execPolicy: ExecPolicy get() = ExecPolicy.Direct

    /** Environment every toolchain process must run with. */
    fun environment(): Map<String, String>

    /**
     * [environment] for a process that runs programs built here: a build system's own checks
     * (Meson runs a test program), test runs and the program itself. [needed] is the program's
     * `DT_NEEDED` entries when it is known (see [LibraryConflicts]).
     */
    fun programEnvironment(needed: Collection<String> = emptyList()): Map<String, String> = environment()

    /** Flags added to every compile command (target, sysroot...). */
    fun baseCompileFlags(): List<String>

    /** Flags added to every link command. */
    fun baseLinkFlags(): List<String>

    /** Shared runtime libraries a program built with this toolchain needs at run time. */
    fun runtimeLibraries(): List<File>

    /** Returns the names of required tools that are missing, empty when ready. */
    fun missingComponents(): List<String>
}
