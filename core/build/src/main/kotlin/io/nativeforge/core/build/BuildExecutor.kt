package io.nativeforge.core.build

import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.build.diagnostics.DiagnosticParser
import io.nativeforge.core.build.diagnostics.Severity
import io.nativeforge.core.build.diagnostics.ToolchainDiagnosticParser
import io.nativeforge.core.build.model.ArtifactResolution
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildPlan
import io.nativeforge.core.build.model.BuildResult
import io.nativeforge.core.build.model.BuildStep
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.common.process.ProcessEvent
import io.nativeforge.core.common.process.ProcessRunner
import io.nativeforge.core.common.text.AnsiText
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.channelFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.sync.withPermit
import java.io.File
import java.io.IOException
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Runs the steps of a [BuildPlan] in order, stopping at the first failure.
 *
 * Neighbouring [BuildStep.parallel] steps run at the same time, at most [BuildPlan.parallelJobs]
 * of them. Their output is held until each one finishes, so the lines of one compile (an error
 * and its notes) stay together in the log. After a failure no new step starts; the ones
 * already running finish and report their errors too.
 *
 * A step whose process cannot start (its program is missing) fails with exit code -1 and a
 * line saying why, so the flow always ends with [BuildEvent.Finished].
 */
class BuildExecutor(
    private val processRunner: ProcessRunner,
    private val diagnosticParser: DiagnosticParser = ToolchainDiagnosticParser(),
    private val clock: () -> Long = System::currentTimeMillis,
) {

    fun execute(plan: BuildPlan): Flow<BuildEvent> = channelFlow {
        val start = clock()
        val diagnostics = mutableListOf<Diagnostic>()
        val total = plan.steps.size
        val reporting = Mutex() // one step's events at a time; also guards diagnostics

        // Callers hold [reporting].
        suspend fun sendLines(lines: List<ProcessEvent.Output>) {
            for (line in lines) {
                // Tools may color their output (see CompilerFlags.COLOR_DIAGNOSTICS); parsers read it plain.
                val plain = AnsiText.strip(line.line)
                send(BuildEvent.Output(line.stream, plain, line.line))
                diagnosticParser.parse(plain)?.let {
                    diagnostics += it
                    send(BuildEvent.DiagnosticReported(it))
                }
            }
        }

        /** Runs one step and returns its exit code. Streams its output unless [buffered]. */
        suspend fun run(index: Int, step: BuildStep, buffered: Boolean): Int {
            step.process.workingDirectory.mkdirs()
            send(if (buffered) BuildEvent.StepLaunched(index, total, step) else BuildEvent.StepStarted(index, total, step))
            val held = mutableListOf<ProcessEvent.Output>()
            var exitCode = -1
            var startError: String? = null
            var started = false
            try {
                processRunner.run(step.process).collect { event ->
                    started = true
                    when (event) {
                        is ProcessEvent.Output -> if (buffered) held += event else reporting.withLock { sendLines(listOf(event)) }
                        is ProcessEvent.Exited -> exitCode = event.exitCode
                    }
                }
            } catch (e: IOException) {
                // Usually ProcessBuilder.start() failing: the program is missing or not executable.
                exitCode = -1
                val program = step.process.command.first()
                val reason = e.message ?: e.javaClass.simpleName
                startError = if (started) "$program stopped: $reason" else "Could not start $program: $reason"
            }
            reporting.withLock {
                if (buffered) send(BuildEvent.StepStarted(index, total, step))
                sendLines(held)
                // Sent as is: not a compiler line, so the diagnostic parser does not see it.
                (startError ?: signalMessage(step, exitCode))?.let { send(BuildEvent.Output(OutputStream.STDERR, it)) }
                send(BuildEvent.StepFinished(step, exitCode))
            }
            return exitCode
        }

        var success = true
        var index = 0
        while (index < total && success) {
            val step = plan.steps[index]
            // A run of parallel steps, or a single ordinary step.
            var end = index + 1
            if (step.parallel) while (end < total && plan.steps[end].parallel) end++
            if (end - index == 1 || plan.parallelJobs <= 1) {
                for (i in index until end) {
                    if (run(i, plan.steps[i], buffered = false) != 0) {
                        success = false
                        break
                    }
                }
            } else {
                val permits = Semaphore(plan.parallelJobs)
                val failed = AtomicBoolean(false)
                coroutineScope {
                    (index until end).map { i ->
                        async {
                            permits.withPermit {
                                if (!failed.get() && run(i, plan.steps[i], buffered = true) != 0) failed.set(true)
                            }
                        }
                    }.awaitAll()
                }
                success = !failed.get()
            }
            index = end
        }

        success = success && diagnostics.none { it.severity == Severity.ERROR }
        var artifact = plan.artifact
        if (success && !plan.requiresArtifact) {
            send(BuildEvent.Finished(BuildResult(true, null, diagnostics, clock() - start)))
            return@channelFlow
        }
        var resolved = false
        if (success) {
            when (val resolution = plan.resolveArtifact?.invoke() ?: ArtifactResolution.Unknown) {
                is ArtifactResolution.Found -> {
                    resolution.note?.let { send(BuildEvent.Output(OutputStream.STDOUT, it)) }
                    if (resolution.file.isFile) {
                        artifact = artifact.copy(file = resolution.file)
                        resolved = true
                        send(BuildEvent.Output(OutputStream.STDOUT, "Program: ${resolution.file.path}"))
                    } else {
                        success = false
                        send(BuildEvent.Output(OutputStream.STDERR, "The build finished but ${resolution.file.path} was not written."))
                    }
                }
                is ArtifactResolution.Failed -> {
                    success = false
                    send(BuildEvent.Output(OutputStream.STDERR, resolution.message))
                }
                ArtifactResolution.Unknown -> Unit
            }
        }
        // isFile, not exists(): a configured path that names a folder (a CMake build without a
        // target named the build folder itself) is no program, so the newest program is looked for.
        if (success && !resolved && !artifact.file.isFile) {
            val found = plan.artifactSearchRoot?.let { ArtifactLocator.newest(it, artifact.kind, start) }
            if (found != null) {
                artifact = artifact.copy(file = found)
                send(BuildEvent.Output(OutputStream.STDOUT, "Program: ${found.path}"))
            } else {
                success = false
                send(
                    BuildEvent.Output(
                        OutputStream.STDERR,
                        "The build finished but ${artifact.file.path} was not found. " +
                            "Set the program file in Build settings.",
                    ),
                )
            }
        }
        send(
            BuildEvent.Finished(
                BuildResult(
                    success = success,
                    artifact = artifact.takeIf { success },
                    diagnostics = diagnostics,
                    durationMillis = clock() - start,
                ),
            ),
        )
    }

    /** Explains a tool that Android stopped, which prints nothing itself; null for ordinary exit codes. */
    private fun signalMessage(step: BuildStep, exitCode: Int): String? {
        val name = SIGNALS[exitCode - SIGNAL_EXIT] ?: return null
        return "${File(step.process.command.first()).name} was stopped by the system: $name"
    }

    private companion object {
        /** A process killed by signal N reports this plus N. */
        const val SIGNAL_EXIT = 128

        val SIGNALS = mapOf(
            4 to "illegal instruction (SIGILL): it does not support this device's processor or Android version",
            6 to "aborted (SIGABRT)",
            7 to "invalid memory access (SIGBUS)",
            9 to "killed (SIGKILL), usually because the device ran out of memory",
            11 to "invalid memory access (SIGSEGV)",
            31 to "forbidden system call (SIGSYS): it does not support this Android version",
        )
    }
}
