package io.nativeforge.core.common.process

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.channelFlow
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.launch
import kotlinx.coroutines.runInterruptible
import java.io.InputStream
import java.util.concurrent.TimeUnit

/**
 * [ProcessRunner] backed by [ProcessBuilder]; works on both the JVM and Android.
 *
 * [priority] is the Java thread priority processes start from. On Android a thread's
 * priority is its nice value and a forked process inherits it, so a lower priority makes
 * the process (and everything it starts) yield the CPU to the app; the app lowers it for
 * builds when the phone is hot. Desktop JVMs ignore it.
 */
class JvmProcessRunner(
    private val dispatcher: CoroutineDispatcher = Dispatchers.IO,
    private val priority: () -> Int = { Thread.NORM_PRIORITY },
    /** How long a cancelled process gets to end after SIGTERM before it is killed. */
    private val stopGraceMillis: Long = STOP_GRACE_MILLIS,
    private val execPolicy: ExecPolicy = ExecPolicy.Direct,
) : ProcessRunner {

    override fun run(spec: ProcessSpec): Flow<ProcessEvent> = channelFlow {
        val start = execPolicy.prepare(spec.command, spec.environment)
        val builder = ProcessBuilder(start.command).directory(spec.workingDirectory)
        builder.environment().apply {
            if (spec.clearEnvironment) clear()
            putAll(start.environment)
        }
        val process = start(builder, priority().coerceIn(Thread.MIN_PRIORITY, Thread.MAX_PRIORITY))
        process.outputStream.close()

        val stdout = launch { pump(process.inputStream) { send(ProcessEvent.Output(OutputStream.STDOUT, it)) } }
        val stderr = launch { pump(process.errorStream) { send(ProcessEvent.Output(OutputStream.STDERR, it)) } }

        launch {
            val exitCode = runInterruptible { process.waitFor() }
            stdout.join()
            stderr.join()
            send(ProcessEvent.Exited(exitCode))
            channel.close()
        }

        awaitClose { stop(process, stopGraceMillis) }
    }.flowOn(dispatcher)

    /** Starts the process from a thread of [priority] (a short-lived one, so pool threads keep theirs). */
    private fun start(builder: ProcessBuilder, priority: Int): Process {
        if (priority == Thread.currentThread().priority) return builder.start()
        var process: Process? = null
        var error: Throwable? = null
        val starter = Thread({ try { process = builder.start() } catch (t: Throwable) { error = t } }, "nf-process-start")
        starter.priority = priority
        starter.start()
        starter.join()
        error?.let { throw it }
        return process!!
    }

    private suspend fun pump(stream: InputStream, emit: suspend (String) -> Unit) {
        val reader = BoundedLineReader(stream.bufferedReader())
        while (true) {
            val line = runInterruptible { reader.readLine() } ?: break
            emit(line)
        }
    }

    companion object {
        const val STOP_GRACE_MILLIS = 2_000L

        /**
         * Ends a process that is no longer wanted. SIGTERM first: make, ninja and cmake catch it
         * and stop the compilers they started, which a SIGKILL of the parent alone would leave
         * running (orphaned clang processes kept the CPU busy after "Stop"). Whatever still runs
         * after [graceMillis] is killed. Returns at once, or after [graceMillis] when a thread is
         * stuck writing to the process's input.
         */
        fun stop(process: Process, graceMillis: Long = STOP_GRACE_MILLIS) {
            if (!process.isAlive) return
            // Before destroy(), which closes the process's input after the signal and so waits for a
            // thread blocked in a write to it: only the kill below ends that write.
            BackgroundThreads.start("nf-process-stop") {
                if (!process.waitFor(graceMillis, TimeUnit.MILLISECONDS)) process.destroyForcibly()
            }
            process.destroy()
        }
    }
}
