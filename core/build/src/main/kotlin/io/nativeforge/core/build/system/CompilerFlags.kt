package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.RuntimeKind
import java.io.File

/** Flag computation shared by every build system so they behave consistently. */
internal object CompilerFlags {

    fun artifactKind(request: BuildRequest): ArtifactKind =
        if (request.project.config.runtime.producesSharedLibrary) ArtifactKind.SHARED_LIBRARY else ArtifactKind.EXECUTABLE

    /**
     * Optimization and debug flags. Debug builds keep the DWARF data in `.dwo` files next to
     * the objects (`-gsplit-dwarf`), so the linker reads and writes much less. Release builds put
     * each function and variable in its own section, so the link can drop unused ones.
     */
    fun optimization(request: BuildRequest): List<String> = when (request.buildType) {
        BuildType.DEBUG -> listOf("-O0", "-g") + if (request.toolchain.supportsSplitDwarf) listOf("-gsplit-dwarf") else emptyList()
        BuildType.RELEASE -> listOf("-O2", "-DNDEBUG") + RELEASE_SECTION_FLAGS
    }

    val RELEASE_SECTION_FLAGS = listOf("-ffunction-sections", "-fdata-sections")

    /**
     * Release links drop unused sections and strip the symbol table (`-s`): smaller programs
     * and exported APKs. The dynamic symbols that hosts look up (`ANativeActivity_onCreate`,
     * `SDL_main`) stay, since stripping only removes `.symtab` and debug data.
     */
    val RELEASE_LINK_FLAGS = listOf("-Wl,--gc-sections", "-s")

    /**
     * Colored compiler diagnostics, for the builds whose output only the IDE reads (the built-in
     * build). The output panel shows the colors; BuildExecutor strips them before parsing.
     */
    const val COLOR_DIAGNOSTICS = "-fdiagnostics-color=always"

    /** Makes Ninja and CMake's Makefiles keep colors when their output goes to a pipe. */
    val FORCE_COLOR_ENVIRONMENT = mapOf("CLICOLOR_FORCE" to "1")

    /** ThinLTO for the built-in build's release builds, when the linker is lld. */
    fun usesThinLto(request: BuildRequest): Boolean =
        request.buildType == BuildType.RELEASE && request.toolchain.supportsThinLto

    /**
     * Flags common to C and C++ compilation, excluding the language standard.
     * [optimize] is false for CMake, which adds its own flags for the build type.
     */
    fun compile(request: BuildRequest, optimize: Boolean = true): List<String> = buildList {
        val project = request.project
        addAll(request.toolchain.baseCompileFlags())
        if (optimize) addAll(optimization(request))
        if (artifactKind(request) == ArtifactKind.SHARED_LIBRARY) add("-fPIC")
        add("-DNATIVEFORGE=1")
        add("-DNATIVEFORGE_RUNTIME_${project.config.runtime.name}=1")
        add("-I${project.sourceDirectory.path}")
        File(project.root, "include").takeIf { it.isDirectory }?.let { add("-I${it.path}") }
        // Headers written by code generators (ui.slint -> ui.h), included as "ui.h".
        if (request.dependencies.any { it.generators.isNotEmpty() }) add("-I${generatedDirectory(request).path}")
        request.dependencies.forEach { dep ->
            // -isystem: warnings inside library headers (raygui, glm...) are not the user's problem.
            dep.includeDirectories.forEach { add("-isystem"); add(it.path) }
            addAll(dep.compileFlags)
        }
        addAll(project.config.compilerFlags)
    }

    /** Where the built-in build writes the files of packages' code generators. */
    fun generatedDirectory(request: BuildRequest): File =
        File(request.project.buildDirectory(request.buildType), "generated")

    fun link(request: BuildRequest): List<String> = linkOptions(request) + linkLibraries(request)

    /**
     * Linker options that may appear anywhere on the command line (before the objects).
     * The packages' library folders come first among our `-L` flags, though clang's config file
     * still puts the toolchain folder before them: package libraries are therefore linked by
     * path (see [PackageLibraries]), and these folders serve the rpath and other `-l` flags.
     */
    fun linkOptions(request: BuildRequest): List<String> = buildList {
        request.dependencies.asReversed().forEach { dep ->
            dep.libraryDirectories.forEach {
                add("-L${it.path}")
                add("-Wl,-rpath,${it.path}")
            }
        }
        addAll(request.toolchain.baseLinkFlags())
        if (request.buildType == BuildType.RELEASE) addAll(RELEASE_LINK_FLAGS)
        if (artifactKind(request) == ArtifactKind.SHARED_LIBRARY) {
            add("-shared")
            addAll(SHARED_LIBRARY_GUARDS)
        }
        addAll(entryPoint(request))
    }

    /**
     * Keeps the NativeActivity entry point exported even when it comes from a static library
     * (android_native_app_glue, raylib, sfml-main). It pulls in code that needs the program's
     * own `android_main` or `main`, so it belongs on the program's link only.
     */
    fun entryPoint(request: BuildRequest): List<String> =
        if (request.project.config.runtime == RuntimeKind.NATIVE_ACTIVITY) ENTRY_POINT_LINK_FLAGS else emptyList()

    val ENTRY_POINT_LINK_FLAGS = listOf("-Wl,-u,ANativeActivity_onCreate")

    /**
     * Libraries, which must come after the objects that use them. Package libraries are given
     * as file paths, also when named with `-l` in a package's or the project's linker flags.
     */
    fun linkLibraries(request: BuildRequest): List<String> = buildList {
        val libraries = PackageLibraries(request)
        // Dependencies arrive dependencies-first; static archives must be linked dependents-first.
        request.dependencies.asReversed().forEach { dep ->
            dep.linkLibraries.forEach { add(libraries.link(it)) }
            dep.linkFlags.forEach { add(libraries.rewrite(it)) }
        }
        request.project.config.linkerFlags.forEach { add(libraries.rewrite(it)) }
        // libm is separate from libc on Android; C code calling sinf() etc. needs it.
        add("-lm")
    }

    /** What each package library name links (a path, or `-lname`), for CMake's NATIVEFORGE_LIBRARIES. */
    fun packageLibraryArguments(request: BuildRequest): List<String> {
        val libraries = PackageLibraries(request)
        return request.dependencies.asReversed().flatMap { it.linkLibraries }.map(libraries::link)
    }

    /**
     * A shared library may link with undefined symbols, which then only fail when
     * the program is opened ("cannot locate symbol"), so the window just closes.
     * Report them at link time instead, as the NDK's own build systems do.
     */
    val SHARED_LIBRARY_GUARDS = listOf("-Wl,--no-undefined")

    fun runtimeLibraries(request: BuildRequest): List<File> =
        (request.toolchain.runtimeLibraries().filter { it.exists() } +
            request.dependencies.flatMap { it.runtimeLibraries }).distinct()

    fun artifactFile(request: BuildRequest, outputDir: File): File = when (artifactKind(request)) {
        ArtifactKind.SHARED_LIBRARY -> File(outputDir, "libmain.so")
        ArtifactKind.EXECUTABLE -> File(outputDir, executableName(request.project.name))
    }

    fun executableName(projectName: String): String =
        projectName.replace(Regex("[^A-Za-z0-9_.-]"), "_").ifEmpty { "program" }
}
