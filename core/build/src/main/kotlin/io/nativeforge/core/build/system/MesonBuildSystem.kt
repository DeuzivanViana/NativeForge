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
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.Toolchain
import java.io.File

/**
 * Sets up the project's meson.build in its own build folder with `meson setup`, then builds
 * it with Ninja.
 *
 * Meson comes from the bundled `meson` package ([BuildSystemKind.toolPackages]), a copy of
 * Meson's source tree run with Termux's Python ([Toolchain.python]). Termux has no Meson
 * package, and `pip` would fetch unpinned code.
 *
 * NativeForge's compiler, flags and package libraries go through a Meson native file
 * ([NATIVE_FILE]): the project's meson.build needs no change, and its `nativeforge` property
 * tells NativeForge builds apart from desktop ones. Setup only runs when the folder is not set
 * up yet or when its arguments or the native file changed (a stamp records the last
 * successful one); otherwise Ninja re-runs Meson by itself when meson.build changes.
 *
 * The program comes from Meson's introspection ([MesonIntrospection]): [ProjectConfig.runTarget],
 * else [ProjectConfig.buildTarget], else the build's only program (or the one that is not a test).
 *
 * [ProjectConfig.runTarget]: io.nativeforge.core.project.model.ProjectConfig.runTarget
 * [ProjectConfig.buildTarget]: io.nativeforge.core.project.model.ProjectConfig.buildTarget
 */
class MesonBuildSystem : BuildSystem {

    override val kind: BuildSystemKind = BuildSystemKind.MESON

    override fun plan(request: BuildRequest): BuildPlan {
        val project = request.project
        val toolchain = request.toolchain
        val config = project.config
        require(File(project.root, "meson.build").isFile) { "meson.build not found in ${project.root}" }
        TargetNames.requireValid(config.buildTarget, config.runTarget)
        val meson = mesonScript(request)
        requireNotNull(meson) { "Meson is not installed. Build again to install the meson package, or install it in Packages." }
        require(toolchain.python.exists()) { "Meson needs python, which is not installed. Install the python package in Packages." }

        val buildDir = buildDirectory(project, request.buildType)
        buildDir.mkdirs()
        // Meson builds with -fdiagnostics-color=always (b_colorout); Ninja keeps those colors in
        // its piped output only when forced, and the toolchain turns forcing off for tools.
        val env = toolchain.programEnvironment() + ("NINJA" to toolchain.ninja.path) + CompilerFlags.FORCE_COLOR_ENVIRONMENT

        val nativeFile = File(buildDir, NATIVE_FILE)
        val nativeText = nativeFile(request)
        SafeFiles.writeTextIfChanged(nativeFile, nativeText)
        val arguments = buildList {
            addAll(listOf("--native-file", nativeFile.path))
            add("--buildtype=" + if (request.buildType == BuildType.DEBUG) "debug" else "release")
            config.mesonOptions.forEach { (key, value) -> add("-D$key=$value") }
            addAll(listOf(buildDir.path, project.root.path))
        }
        val stampText = (listOf(meson.path) + arguments + nativeText).joinToString("\n")
        val stamp = File(buildDir, SETUP_STAMP)
        val configured = File(buildDir, "meson-private/coredata.dat").isFile && File(buildDir, "build.ninja").isFile
        val upToDate = configured && runCatching { stamp.readText() == stampText }.getOrDefault(false)

        val steps = mutableListOf<BuildStep>()
        if (!upToDate) {
            val pending = File(buildDir, PENDING_STAMP)
            pending.writeText(stampText)
            val setup = listOf(toolchain.python.path, "-c", COLOR_CONSOLE, meson.path, "setup") + (if (configured) listOf("--reconfigure") else emptyList()) + arguments
            // The stamp is only moved into place when Meson succeeded, so a failed setup runs again.
            val command = listOf(toolchain.shell.path, "-c", SETUP_SCRIPT, "meson-setup", pending.path, stamp.path) + setup
            steps += BuildStep(if (configured) "Reconfiguring with Meson" else "Configuring with Meson", ProcessSpec(command, project.root, env))
        }

        val target = config.buildTarget.trim().takeUnless { request.allTargets || it.isEmpty() }
        val build = buildList {
            addAll(listOf(toolchain.ninja.path, "-C", buildDir.path, "-j", request.parallelJobs.toString()))
            addAll(config.buildArguments)
            target?.let(::add)
        }
        steps += BuildStep("Building " + (target?.let { "target '$it'" } ?: "all targets"), ProcessSpec(build, project.root, env))

        val kind = CompilerFlags.artifactKind(request)
        val explicit = config.artifactPath?.takeIf { it.isNotBlank() }?.let { path ->
            requireNotNull(SafeFiles.resolveInside(project.root, path)) { "The program file must be inside the project: $path" }
        }
        val programTarget = config.runTarget.trim().ifEmpty { config.buildTarget.trim() }
        val artifact = explicit ?: when {
            programTarget.isEmpty() -> CompilerFlags.artifactFile(request, buildDir)
            kind == ArtifactKind.SHARED_LIBRARY -> TargetNames.programFile(buildDir, "lib$programTarget.so")
            else -> TargetNames.programFile(buildDir, programTarget)
        }
        val resolver = if (explicit != null) null else {
            { CMakeRunTarget.resolve(MesonIntrospection.programs(buildDir), programTarget, kind, tool = "Meson") }
        }
        return BuildPlan(
            steps = steps,
            artifact = BuildArtifact(artifact, kind, CompilerFlags.runtimeLibraries(request)),
            artifactSearchRoot = buildDir,
            resolveArtifact = resolver,
            requiresArtifact = !request.allTargets,
        )
    }

    /** The Meson machine file with NativeForge's compilers, flags and libraries. */
    private fun nativeFile(request: BuildRequest): String = buildString {
        val toolchain = request.toolchain
        val ccache = CompilerCache.launcher(request)
        fun compiler(file: File) = if (ccache != null) list(listOf(ccache.path, file.path)) else quote(file.path)
        val compile = CompilerFlags.compile(request, optimize = false) +
            if (request.buildType == BuildType.RELEASE) CompilerFlags.RELEASE_SECTION_FLAGS else emptyList()
        // shared_library() adds -shared itself; the shared-library guards stay (they only
        // reject undefined symbols, which Meson's b_lundef does too).
        val entry = CompilerFlags.entryPoint(request)
        // Meson links a test program with c_link_args when it checks the compilers. The entry
        // point would pull in code that needs the program's android_main, so it goes to the
        // target that asks for it through the property. A meson.build that does not ask (older
        // projects, imported ones) still gets it here, as before.
        val entryForTarget = asksForEntryPoint(request)
        val link = CompilerFlags.linkOptions(request).filterNot { it == "-shared" || (entryForTarget && it in entry) } +
            CompilerFlags.linkLibraries(request)
        appendLine("# Written by NativeForge before every build; edit Build settings instead.")
        appendLine("[binaries]")
        appendLine("c = ${compiler(toolchain.cCompiler)}")
        appendLine("cpp = ${compiler(toolchain.cxxCompiler)}")
        appendLine("pkg-config = ${quote(toolchain.pkgConfig.path)}")
        request.dependencies.firstNotNullOfOrNull { it.tools[CYTHON_TOOL] }?.let { cython ->
            appendLine("cython = ${list(listOf(toolchain.python.path, cython.path))}")
        }
        appendLine()
        appendLine("[properties]")
        appendLine("nativeforge = true")
        appendLine("$ENTRY_LINK_ARGS_PROPERTY = ${list(if (entryForTarget) entry else emptyList())}")
        appendLine()
        appendLine("[built-in options]")
        appendLine("c_args = ${list(compile)}")
        appendLine("cpp_args = ${list(compile)}")
        appendLine("c_link_args = ${list(link)}")
        appendLine("cpp_link_args = ${list(link)}")
    }

    /** Whether the project's meson.build passes [ENTRY_LINK_ARGS_PROPERTY] to its program. */
    private fun asksForEntryPoint(request: BuildRequest): Boolean =
        runCatching { File(request.project.root, "meson.build").readText() }.getOrDefault("").contains(ENTRY_LINK_ARGS_PROPERTY)

    companion object {
        /** Meson's machine file in the build folder, rewritten before every build. */
        const val NATIVE_FILE = "nativeforge-native.ini"

        /** Arguments and native file of the last successful setup. */
        const val SETUP_STAMP = "nativeforge-setup.txt"

        /** The stamp of the setup that is running; it replaces [SETUP_STAMP] when Meson succeeds. */
        const val PENDING_STAMP = "nativeforge-setup.pending"

        /**
         * Native file property with the link arguments that only the program's own target may
         * take, such as the forced NativeActivity entry point. NativeForge's meson.build passes
         * it to `shared_library(..., link_args:)`.
         */
        const val ENTRY_LINK_ARGS_PROPERTY = "nativeforge_entry_link_args"

        const val MESON_TOOL = "meson"
        const val CYTHON_TOOL = "cython"

        private const val SETUP_SCRIPT = "p=\"$1\"; s=\"$2\"; shift 2; \"$@\" && mv -f \"\$p\" \"\$s\""

        /**
         * `python3 -c` code that runs the meson.py given as first argument, as `python3 meson.py`
         * does, with its console colors on. Meson colors its messages only when stdout is a
         * terminal and has no option for it, but it reads the answer from
         * `sys.stdout.colorize_console` first (mlog.colorize_console), so setting that gives the
         * output panel the colors a terminal shows.
         *
         * `-c` puts the working folder (the project) first on the import path; Meson's folder
         * takes its place before anything else is imported (os is loaded at startup), so a
         * project's own .py files cannot replace modules Meson imports.
         */
        const val COLOR_CONSOLE = "import os, sys; del sys.argv[0]; " +
            "sys.path[0] = os.path.dirname(os.path.abspath(sys.argv[0])); " +
            "sys.stdout.colorize_console = True; " +
            "import runpy; runpy.run_path(sys.argv[0], run_name='__main__')"

        /** `meson.py` of the installed meson package among [request]'s dependencies, or null. */
        fun mesonScript(request: BuildRequest): File? =
            request.dependencies.firstNotNullOfOrNull { it.tools[MESON_TOOL] }?.takeIf { it.isFile }

        /** The folder [project] is set up in, apart from CMake's folders. */
        fun buildDirectory(project: Project, buildType: BuildType): File =
            project.buildDirectory(buildType).let { File(it.parentFile, "${it.name}-meson") }

        /** Runs every test of the build in [buildDir] with `meson test`, [jobs] at a time, showing the logs of the ones that fail. */
        fun testCommand(toolchain: Toolchain, meson: File, buildDir: File, jobs: Int = toolchain.parallelJobs): List<String> = listOf(
            toolchain.python.path, meson.path, "test", "-C", buildDir.path, "--print-errorlogs",
            "--num-processes", jobs.toString(),
        )

        /**
         * [text] as a string in a Meson machine file. Line breaks are escaped too: a flag with a
         * newline in nativeforge.json must not start a new line (a new section) of the file.
         */
        fun quote(text: String): String = "'" + text.replace("\\", "\\\\").replace("'", "\\'")
            .replace("\n", "\\n").replace("\r", "\\r") + "'"

        private fun list(items: List<String>): String = items.joinToString(", ", "[", "]") { quote(it) }
    }
}
