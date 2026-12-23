package io.nativeforge.core.toolchain

import java.io.File

/**
 * Compiler and linker inputs contributed by an installed library package.
 * Produced by core:packages and consumed by the build systems, which keeps
 * those two modules independent of each other.
 */
data class NativeDependency(
    val name: String,
    val includeDirectories: List<File> = emptyList(),
    val libraryDirectories: List<File> = emptyList(),
    /** Library names: linked by file path when one of [libraryDirectories] has them, else with `-l<name>`. */
    val linkLibraries: List<String> = emptyList(),
    val compileFlags: List<String> = emptyList(),
    val linkFlags: List<String> = emptyList(),
    /** Install prefixes added to CMAKE_PREFIX_PATH so find_package() works. */
    val cmakePrefixes: List<File> = emptyList(),
    /** Shared libraries that must be loaded (or bundled) before the program, in order. */
    val runtimeLibraries: List<File> = emptyList(),
    /**
     * C/C++ sources compiled and linked with the program by the built-in build system, for
     * libraries shipped as source (the curses of web builds). Build scripts ignore them.
     */
    val sources: List<File> = emptyList(),
    /**
     * Tools that turn project files into C/C++ before compiling, such as the Slint compiler
     * (`ui.slint` to `ui.h`). Run by the built-in build system; build scripts call them themselves.
     */
    val generators: List<CodeGenerator> = emptyList(),
    /**
     * Programs for build systems, by name: `meson` is Meson's `meson.py`, `cython` Cython's
     * `cython.py` (both run with [Toolchain.python]).
     */
    val tools: Map<String, File> = emptyMap(),
)

/**
 * A code generator run by the built-in build for every project file ending in `.<inputExtension>`.
 *
 * [arguments] may contain `{input}` (the source file), `{output}` (the generated file) and
 * `{depfile}` (a Makefile-style list of the files the output depends on, written by the tool).
 * [output] names the generated file from `{name}`, the input's name without its extension; it
 * is written to a folder of the build directory that is on the include path.
 */
data class CodeGenerator(
    val inputExtension: String,
    val program: File,
    val arguments: List<String>,
    val output: String,
    /** True when [output] is C or C++ to compile and link with the program (Cython), not a header. */
    val compileOutput: Boolean = false,
    /**
     * Where the tool writes its depfile when that cannot be chosen with `{depfile}`, with
     * `{output}` for the generated file: Cython's is `{output}.dep`. Paths in it may be
     * relative to the project folder, which generators run in.
     */
    val depFile: String? = null,
    /** More arguments, added before [arguments], for some input files only. */
    val inputArguments: Map<File, List<String>> = emptyMap(),
)
