package io.nativeforge.core.build.model

import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessSpec
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.toolchain.Toolchain
import java.io.File

/** Input to a build. */
data class BuildRequest(
    val project: Project,
    val toolchain: Toolchain,
    val buildType: BuildType = BuildType.DEBUG,
    val dependencies: List<NativeDependency> = emptyList(),
    /**
     * Build every target instead of the program's, and do not look for a program afterwards:
     * used before running a CMake project's tests. Build systems without targets ignore it.
     */
    val allTargets: Boolean = false,
    /**
     * False while the user has not confirmed a project from outside (see
     * [io.nativeforge.core.project.ProjectTrust]): code intelligence then uses none of the
     * project's settings that can make clang write files.
     */
    val trusted: Boolean = true,
) {
    /**
     * How many files compile at the same time: the project's own number, at most one per core
     * (the project may come from a bigger phone), or the toolchain's automatic one.
     */
    val parallelJobs: Int get() = project.config.ownBuildJobs?.coerceAtMost(toolchain.cores) ?: toolchain.parallelJobs
}

enum class ArtifactKind { EXECUTABLE, SHARED_LIBRARY }

/** The program produced by a build plus what it needs at run time. */
data class BuildArtifact(
    val file: File,
    val kind: ArtifactKind,
    /** Shared libraries to load before [file], in order. */
    val runtimeLibraries: List<File>,
)

/** Which program a build produced, found once the build is over (see [BuildPlan.resolveArtifact]). */
sealed interface ArtifactResolution {
    /** Run [file]; [note] is shown in the build output (which other programs there are, for example). */
    data class Found(val file: File, val note: String? = null) : ArtifactResolution

    /** The configured program does not exist: the build fails with [message]. */
    data class Failed(val message: String) : ArtifactResolution

    /** Nothing to tell: [BuildPlan.artifact] and [BuildPlan.artifactSearchRoot] decide. */
    data object Unknown : ArtifactResolution
}

/** One process invocation of a build. */
data class BuildStep(
    val description: String,
    val process: ProcessSpec,
    /**
     * True when the step does not depend on the parallel steps next to it (each source file's
     * compile step), so the executor may run them at the same time on several cores.
     */
    val parallel: Boolean = false,
)

/** Ordered steps that produce [artifact]. An empty step list means everything is up to date. */
data class BuildPlan(
    val steps: List<BuildStep>,
    val artifact: BuildArtifact,
    /**
     * When [artifact] does not exist after the build, the newest program of the same
     * kind written below this folder during the build is used instead (Make and Ninja
     * projects name their outputs freely).
     */
    val artifactSearchRoot: File? = null,
    /** How many [BuildStep.parallel] steps may run at the same time. */
    val parallelJobs: Int = 1,
    /**
     * Finds the program after a successful build, before [artifact] and [artifactSearchRoot]
     * are looked at: CMake knows its targets' output files only once it has configured.
     */
    val resolveArtifact: (() -> ArtifactResolution)? = null,
    /** False when the build is not meant to produce a program to run (see [BuildRequest.allTargets]). */
    val requiresArtifact: Boolean = true,
)

data class BuildResult(
    val success: Boolean,
    val artifact: BuildArtifact?,
    val diagnostics: List<Diagnostic>,
    val durationMillis: Long,
)

/** Events streamed to the UI while a build runs. */
sealed interface BuildEvent {
    /**
     * A step that runs next to others was launched. Its [StepStarted] comes only with its output,
     * when it ends, so that the log is not mixed; without this event the first seconds of a
     * parallel build would show nothing. For progress, not for logs.
     */
    data class StepLaunched(val index: Int, val total: Int, val step: BuildStep) : BuildEvent
    data class StepStarted(val index: Int, val total: Int, val step: BuildStep) : BuildEvent
    /**
     * One output line. [line] is plain text, for parsers and for anything shown without colors;
     * [styled] is the line as the tool printed it, with its ANSI color sequences (see AnsiText).
     */
    data class Output(val stream: OutputStream, val line: String, val styled: String = line) : BuildEvent
    data class DiagnosticReported(val diagnostic: Diagnostic) : BuildEvent
    data class StepFinished(val step: BuildStep, val exitCode: Int) : BuildEvent
    data class Finished(val result: BuildResult) : BuildEvent
}
