package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.CMakeGenerator
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.Toolchain
import java.io.File

/**
 * Configures the project's CMakeLists.txt with the generator chosen in the project
 * (Ninja or Unix Makefiles), then builds the configured target.
 *
 * Installed packages work without editing the CMakeLists.txt: their headers are on the
 * include path and their libraries are appended to every link through
 * CMAKE_<LANG>_STANDARD_LIBRARIES. CMAKE_PREFIX_PATH also lets `find_package()` find them,
 * and NATIVEFORGE_LIBRARIES lists them for `target_link_libraries()`.
 *
 * Before configuring, a CMake File API query is written ([CMakeFileApi]); once the build is
 * over, the reply says where the program of [ProjectConfig.runTarget] (or of the build target)
 * really is, so a program in a subfolder or renamed with `OUTPUT_NAME` runs, not the newest
 * file of the build folder.
 *
 * NativeForge's variables go through an initial-cache script ([CMakeInitialCache]) so CMake
 * does not warn about the ones a project ignores; the project's own options
 * ([ProjectConfig.cmakeOptions]) stay `-D` options and win.
 *
 * With a preset ([ProjectConfig.cmakePreset]), `cmake --preset` applies it before that script:
 * the compilers stay NativeForge's, flags and prefixes of both are joined, and the preset
 * decides the build type (see [CMakePresetChoice]).
 */
class CMakeBuildSystem : BuildSystem {

    override val kind: BuildSystemKind = BuildSystemKind.CMAKE

    override fun plan(request: BuildRequest): BuildPlan {
        val project = request.project
        val toolchain = request.toolchain
        val config = project.config
        require(File(project.root, "CMakeLists.txt").isFile) { "CMakeLists.txt not found in ${project.root}" }
        TargetNames.requireValid(config.cmakeTarget, config.runTarget)
        val choice = CMakePresetChoice.of(request)
        val preset = choice?.preset
        val generator = preset?.generator?.let { name -> CMakeGenerator.entries.firstOrNull { it.cmakeName == name } } ?: config.cmakeGenerator
        if (generator == CMakeGenerator.MAKEFILES) {
            require(toolchain.make.exists()) { "make is not installed. Reinstall the toolchain from Settings." }
        }

        val buildDir = choice?.buildDirectory(project) ?: buildDirectory(project, request.buildType)
        val env = toolchain.programEnvironment() + CompilerFlags.FORCE_COLOR_ENVIRONMENT + ExternalBuildEnvironment.identity(request)

        val compileFlags = (
            CompilerFlags.compile(request, optimize = false) +
                if (request.buildType == BuildType.RELEASE) CompilerFlags.RELEASE_SECTION_FLAGS else emptyList()
            ).joinToString(" ")
        val linkOptions = CompilerFlags.linkOptions(request)
            .filterNot { it == "-shared" || it in CompilerFlags.SHARED_LIBRARY_GUARDS }
            .joinToString(" ")
        val libraries = CompilerFlags.linkLibraries(request).joinToString(" ")
        val prefixPath = request.dependencies.flatMap { it.cmakePrefixes }.joinToString(";") { it.path }

        val definitions = linkedMapOf(
            "CMAKE_BUILD_TYPE" to if (request.buildType == BuildType.DEBUG) "Debug" else "Release",
            "CMAKE_MAKE_PROGRAM" to (if (generator == CMakeGenerator.NINJA) toolchain.ninja else toolchain.make).path,
            "CMAKE_C_COMPILER" to toolchain.cCompiler.path,
            "CMAKE_CXX_COMPILER" to toolchain.cxxCompiler.path,
            "CMAKE_C_FLAGS" to compileFlags,
            "CMAKE_CXX_FLAGS" to compileFlags,
            "CMAKE_EXE_LINKER_FLAGS" to linkOptions,
            "CMAKE_SHARED_LINKER_FLAGS" to (listOf(linkOptions) + CompilerFlags.SHARED_LIBRARY_GUARDS).joinToString(" "),
            "CMAKE_MODULE_LINKER_FLAGS" to linkOptions,
            "CMAKE_C_STANDARD_LIBRARIES" to libraries,
            "CMAKE_CXX_STANDARD_LIBRARIES" to libraries,
            "CMAKE_EXPORT_COMPILE_COMMANDS" to "ON",
            // CMake 3.24+ adds the compiler's color flag to the build but not to try_compile
            // checks, which match the compiler's plain output. A -D from the project overrides it.
            "CMAKE_COLOR_DIAGNOSTICS" to "ON",
            "NATIVEFORGE" to "ON",
            "NATIVEFORGE_RUNTIME" to config.runtime.name,
            // Paths for package libraries, so target_link_libraries() never picks Termux's copies.
            "NATIVEFORGE_LIBRARIES" to CompilerFlags.packageLibraryArguments(request)
                .joinToString(";") { it.removePrefix("-l") },
            "NATIVEFORGE_INCLUDE_DIRS" to request.dependencies.flatMap { it.includeDirectories }.joinToString(";") { it.path },
        )
        if (prefixPath.isNotEmpty()) definitions["CMAKE_PREFIX_PATH"] = prefixPath
        CompilerCache.launcher(request)?.let { ccache ->
            definitions["CMAKE_C_COMPILER_LAUNCHER"] = ccache.path
            definitions["CMAKE_CXX_COMPILER_LAUNCHER"] = ccache.path
        }
        // Also when unused: a build folder configured with ccache keeps calling it otherwise. A preset's
        // "ccache" or "sccache" may not be installed either; NativeForge knows what is.
        LAUNCHERS.forEach { definitions.putIfAbsent(it, "") }
        val presetVariables = preset?.variables.orEmpty()
        if (choice != null) {
            definitions[PRESET_VARIABLE] = choice.name
            if (!choice.forceRelease) PRESET_WINS.filter { it in presetVariables }.forEach(definitions::remove)
        }
        val initialCache = CMakeInitialCache.write(File(buildDir, INITIAL_CACHE), definitions, extended = presetVariables intersect EXTENDED)
        // The configure then reports every target's output file (see CMakeFileApi).
        CMakeFileApi.writeQuery(buildDir)
        val runTarget = config.runTarget.trim()
        val targets = if (request.allTargets || config.cmakeTarget.isBlank()) emptyList() else listOf(config.cmakeTarget, runTarget).filter(String::isNotEmpty).distinct()

        val configure = buildList {
            add(toolchain.cmake.path)
            choice?.let { add("--preset=${it.name}") }
            if (needsFreshConfigure(buildDir, generator, choice?.name.orEmpty())) add("--fresh")
            // These replace the generator and binaryDir of a preset.
            addAll(listOf("-G", generator.cmakeName, "-S", project.root.path, "-B", buildDir.path))
            // -C before -D: CMake applies them in order, so the project's options override ours.
            addAll(listOf("-C", initialCache.path))
            config.cmakeOptions.forEach { (key, value) -> add("-D$key=$value") }
        }
        val build = buildList {
            addAll(listOf(toolchain.cmake.path, "--build", buildDir.path, "--parallel", request.parallelJobs.toString()))
            if (targets.isNotEmpty()) add("--target").also { addAll(targets) }
            if (generator == CMakeGenerator.MAKEFILES || config.buildArguments.isNotEmpty()) add("--")
            // Termux's make defaults to Termux's own shell path, which does not exist here.
            if (generator == CMakeGenerator.MAKEFILES) add("SHELL=${toolchain.shell.path}")
            addAll(config.buildArguments)
        }

        val kind = CompilerFlags.artifactKind(request)
        val explicit = config.artifactPath?.takeIf { it.isNotBlank() }?.let { path ->
            requireNotNull(SafeFiles.resolveInside(project.root, path)) { "The program file must be inside the project: $path" }
        }
        // The target whose program runs; empty lets the resolver pick among the build's programs.
        val programTarget = runTarget.ifEmpty { config.cmakeTarget.trim() }
        val artifact = explicit
            ?: when {
                // Used only when CMake reported no targets (see resolveArtifact): the usual name,
                // else the executor picks the newest program of the right kind in the build folder.
                programTarget.isEmpty() -> CompilerFlags.artifactFile(request, buildDir)
                kind == ArtifactKind.SHARED_LIBRARY -> TargetNames.programFile(buildDir, "lib$programTarget.so")
                else -> TargetNames.programFile(buildDir, programTarget)
            }
        val resolver = if (explicit != null) null else { { CMakeRunTarget.resolve(CMakeFileApi.programs(buildDir), programTarget, kind) } }
        val targetName = targets.joinToString(", ").ifEmpty { "all" }
        return BuildPlan(
            steps = listOf(
                BuildStep("Configuring with CMake (${listOfNotNull(choice?.let { "preset ${it.name}" }, generator.cmakeName).joinToString()})", ProcessSpec(configure, project.root, env)),
                BuildStep("Building target '$targetName'", ProcessSpec(build, project.root, env)),
            ),
            artifact = BuildArtifact(artifact, kind, CompilerFlags.runtimeLibraries(request)),
            artifactSearchRoot = buildDir,
            resolveArtifact = resolver,
            requiresArtifact = !request.allTargets,
        )
    }

    companion object {
        /** Initial-cache script in the build folder, rewritten before every configure. */
        const val INITIAL_CACHE = "nativeforge-init.cmake"

        /** Cache entry naming the preset a build folder was configured with. */
        const val PRESET_VARIABLE = "NATIVEFORGE_PRESET"

        private val LAUNCHERS = listOf("CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER")

        /** NativeForge's defaults, left out when the preset sets them. */
        private val PRESET_WINS = listOf("CMAKE_BUILD_TYPE", "CMAKE_COLOR_DIAGNOSTICS")

        /** Variables that hold NativeForge's value and then the preset's. */
        private val EXTENDED = setOf(
            "CMAKE_C_FLAGS", "CMAKE_CXX_FLAGS",
            "CMAKE_EXE_LINKER_FLAGS", "CMAKE_SHARED_LINKER_FLAGS", "CMAKE_MODULE_LINKER_FLAGS",
            "CMAKE_C_STANDARD_LIBRARIES", "CMAKE_CXX_STANDARD_LIBRARIES", "CMAKE_PREFIX_PATH",
        )

        /**
         * The folder [project] is configured in: one per preset, or one per build type and
         * generator without presets, since CMake refuses to switch generators in place.
         */
        fun buildDirectory(project: Project, buildType: BuildType): File =
            CMakePresetChoice.name(project.config, buildType)?.buildDirectory(project)
                ?: project.buildDirectory(buildType).let {
                    if (project.config.cmakeGenerator == CMakeGenerator.NINJA) it else File(it.parentFile, "${it.name}-makefiles")
                }

        /** The folder the debug build with every test is in: a preset project may have a preset for them. Blocking I/O. */
        fun testBuildDirectory(project: Project): File =
            CMakePresetChoice.of(project, BuildType.DEBUG, allTargets = true)?.buildDirectory(project)
                ?: buildDirectory(project, BuildType.DEBUG)

        /**
         * True when [buildDir] was last configured with another generator, which CMake refuses to
         * change, or another preset, whose variables would stay in the cache.
         */
        internal fun needsFreshConfigure(buildDir: File, generator: CMakeGenerator, preset: String): Boolean {
            val cache = File(buildDir, "CMakeCache.txt").takeIf { it.isFile } ?: return false
            val entries = cache.useLines { lines ->
                lines.filter { it.startsWith("CMAKE_GENERATOR:") || it.startsWith("$PRESET_VARIABLE:") }
                    .associate { it.substringBefore(':') to it.substringAfter('=') }
            }
            return entries["CMAKE_GENERATOR"].let { it != null && it != generator.cmakeName } || entries[PRESET_VARIABLE].orEmpty() != preset
        }

        /** Runs every test of the build in [buildDir] with CTest, [jobs] at a time, showing the output of the ones that fail. */
        fun testCommand(toolchain: Toolchain, buildDir: File, jobs: Int = toolchain.parallelJobs): List<String> = listOf(
            toolchain.ctest.path, "--test-dir", buildDir.path, "--output-on-failure", "--parallel", jobs.toString(),
        )
    }
}
