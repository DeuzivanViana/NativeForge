package io.nativeforge.core.usecases

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.process.ProcessEvent
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.ProjectRepository
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.RuntimeKind
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import io.nativeforge.core.toolchain.ElfDynamicInfo
import io.nativeforge.core.toolchain.Toolchain
import kotlinx.coroutines.flow.collect
import kotlinx.coroutines.flow.onEach
import kotlinx.coroutines.withTimeoutOrNull
import java.io.File

/** One bundled example to check: a template in one of its languages with one of its build systems. */
data class ExampleCase(val template: ProjectTemplate, val language: Language, val buildSystem: BuildSystemKind) {
    /** Also the project's name: `voxel-sandbox-cpp-meson`. */
    val name: String get() = "${template.id}-${language.name.lowercase()}-${buildSystem.name.lowercase()}"
}

/** What starting a built example showed. */
sealed interface RunCheck {
    val detail: String

    data class Passed(override val detail: String) : RunCheck
    data class Failed(override val detail: String) : RunCheck
    data class Skipped(override val detail: String) : RunCheck
}

data class ExampleResult(
    val case: ExampleCase,
    val built: Boolean,
    val run: RunCheck?,
    /** The last lines of build output, for a failed build. */
    val log: List<String>,
    val durationMillis: Long,
)

/**
 * Creates every bundled example the way the "New project" screen does, builds it with the
 * IDE's own build ([BuildProjectUseCase]) and starts what it built ([runCheck]). CI runs it on
 * the emulator through the app's `ExamplesMain`, so an example that no longer builds or starts
 * on the device fails there instead of in the user's hands.
 */
class CheckExamplesUseCase(
    private val repository: ProjectRepository,
    private val buildProject: BuildProjectUseCase,
    private val runCheck: suspend (ExampleCase, Project, BuildArtifact) -> RunCheck,
    private val clock: () -> Long = System::currentTimeMillis,
) {

    suspend fun check(case: ExampleCase): ExampleResult {
        val start = clock()
        val options = ProjectOptions(language = case.language, buildSystem = case.buildSystem)
        val project = when (val created = repository.create(case.name, case.template, options)) {
            is Outcome.Success -> created.value
            is Outcome.Failure -> return ExampleResult(case, false, null, listOf(created.error.message), clock() - start)
        }
        val log = ArrayDeque<String>()
        var finished: io.nativeforge.core.build.model.BuildResult? = null
        buildProject.build(project).asBuildEvents().onEach { event ->
            when (event) {
                is BuildEvent.Output -> {
                    log.addLast(event.line)
                    if (log.size > LOG_LINES) log.removeFirst()
                }
                is BuildEvent.Finished -> finished = event.result
                else -> Unit
            }
        }.collect()
        val result = finished
        if (result == null || !result.success) return ExampleResult(case, false, null, log.toList(), clock() - start)
        val artifact = result.artifact
            ?: return ExampleResult(case, true, RunCheck.Skipped("the build names no program"), emptyList(), clock() - start)
        val run = runCheck(case, project, artifact)
        return ExampleResult(case, true, run, emptyList(), clock() - start)
    }

    companion object {
        private const val LOG_LINES = 40

        /** Every language and build system of [templates], or of those whose id is in [ids] when given. */
        fun cases(templates: List<ProjectTemplate>, ids: Collection<String> = emptyList()): List<ExampleCase> =
            templates.filter { ids.isEmpty() || it.id in ids }.flatMap { template ->
                template.languages.flatMap { language -> template.buildSystems.map { ExampleCase(template, language, it) } }
            }

        /** Part [index] of [count] (from 0), for checks split across CI jobs. */
        fun shard(cases: List<ExampleCase>, index: Int, count: Int): List<ExampleCase> =
            cases.filterIndexed { i, _ -> i % count == index }
    }
}

/**
 * Starts a built example the way the device can without a screen. A console program runs with
 * no input until it ends or [timeoutMillis] passes (still running counts as started). A
 * graphical program (a shared library the runner host would load) is loaded with Python's
 * ctypes after its runtime libraries, which runs its constructors and resolves every symbol.
 * Both use [Toolchain.programEnvironment], as the IDE does.
 */
class ExampleRunCheck(
    private val toolchain: Toolchain,
    private val processes: ProcessRunner,
    private val timeoutMillis: Long = 15_000,
    private val needed: (File) -> List<String> = { ElfDynamicInfo.read(it)?.needed.orEmpty() },
) {

    suspend fun check(case: ExampleCase, project: Project, artifact: BuildArtifact): RunCheck = when {
        artifact.kind == ArtifactKind.SHARED_LIBRARY -> load(project, artifact)
        case.template.runtime != RuntimeKind.CONSOLE -> RunCheck.Skipped("${case.template.runtime} program is not a shared library")
        TERMINAL_PACKAGES.any { it in case.template.requiredPackages } -> RunCheck.Skipped("needs a terminal")
        else -> start(project, artifact)
    }

    private suspend fun start(project: Project, artifact: BuildArtifact): RunCheck {
        val spec = ProcessSpec(
            command = listOf(artifact.file.path) + project.config.runArguments,
            workingDirectory = project.root,
            environment = toolchain.programEnvironment(needed(artifact.file)),
        )
        val (exit, output) = run(spec)
        return when (exit) {
            null -> RunCheck.Passed("still running after ${timeoutMillis / 1000} s")
            0 -> RunCheck.Passed("exit 0")
            else -> RunCheck.Failed("exit $exit: " + output.takeLast(OUTPUT_LINES).joinToString(" | "))
        }
    }

    private suspend fun load(project: Project, artifact: BuildArtifact): RunCheck {
        if (!toolchain.python.isFile) return RunCheck.Skipped("python is not installed")
        val libraries = artifact.runtimeLibraries.map(File::getPath) + artifact.file.path
        val spec = ProcessSpec(
            command = listOf(toolchain.python.path, "-c", LOAD_SCRIPT) + libraries,
            workingDirectory = project.root,
            environment = toolchain.programEnvironment(needed(artifact.file)),
        )
        val (exit, output) = run(spec)
        return when (exit) {
            0 -> RunCheck.Passed("loaded")
            null -> RunCheck.Failed("loading did not end in ${timeoutMillis / 1000} s")
            else -> RunCheck.Failed("load failed: " + output.takeLast(OUTPUT_LINES).joinToString(" | "))
        }
    }

    /** The exit code, or null when the process was still running after [timeoutMillis]; and its output. */
    private suspend fun run(spec: ProcessSpec): Pair<Int?, List<String>> {
        val output = mutableListOf<String>()
        var exit: Int? = null
        withTimeoutOrNull(timeoutMillis) {
            processes.run(spec).collect { event ->
                when (event) {
                    is ProcessEvent.Output -> output += event.line
                    is ProcessEvent.Exited -> exit = event.exitCode
                }
            }
        }
        return exit to output
    }

    companion object {
        private const val OUTPUT_LINES = 5

        /** Full-screen terminal programs need a terminal to start. */
        private val TERMINAL_PACKAGES = setOf("ncursesw")

        private const val LOAD_SCRIPT =
            "import ctypes, sys\nfor path in sys.argv[1:]:\n    ctypes.CDLL(path, mode=ctypes.RTLD_GLOBAL)\n"
    }
}
