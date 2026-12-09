package io.nativeforge.core.build

import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.model.BuildResult
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.Project
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emitAll
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.withContext

/**
 * Entry point used by the UI: picks the project's build system, plans and executes.
 *
 * [isTrusted] guards projects that came from outside the IDE (see
 * [io.nativeforge.core.project.ProjectTrust]): their builds are refused until the user
 * confirmed, because build scripts and flags run with the IDE's permissions.
 *
 * Before planning, project files dated in the future are set to now ([FutureTimestamps]),
 * so Make and Ninja do not rebuild or regenerate forever.
 */
class BuildService(
    private val registry: BuildSystemRegistry,
    private val executor: BuildExecutor,
    private val isTrusted: (Project) -> Boolean = { true },
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
    private val clock: () -> Long = System::currentTimeMillis,
) {

    fun build(request: BuildRequest): Flow<BuildEvent> = flow {
        if (!isTrusted(request.project)) {
            emit(BuildEvent.Output(OutputStream.STDERR, ProjectTrust.UNTRUSTED_MESSAGE))
            emit(BuildEvent.Finished(BuildResult(false, null, emptyList(), 0)))
            return@flow
        }
        val missing = request.toolchain.missingComponents()
        if (missing.isNotEmpty()) {
            emit(BuildEvent.Output(OutputStream.STDERR, "Toolchain is not installed (missing: ${missing.joinToString()})."))
            emit(BuildEvent.Finished(BuildResult(false, null, emptyList(), 0)))
            return@flow
        }
        runCatching { request.toolchain.prepare() }
        val project = request.project
        val dated = withContext(dispatchers.io) {
            FutureTimestamps.clamp(project.root, clock(), skipped = setOf(project.buildDirectory))
        }
        FutureTimestamps.report(dated, project.root).forEach { emit(BuildEvent.Output(OutputStream.STDOUT, it)) }
        val plan = try {
            registry.get(request.project.config.buildSystem).plan(request)
        } catch (e: IllegalArgumentException) {
            emit(BuildEvent.Output(OutputStream.STDERR, e.message.orEmpty()))
            emit(BuildEvent.Finished(BuildResult(false, null, emptyList(), 0)))
            return@flow
        }
        if (plan.steps.isEmpty()) {
            emit(BuildEvent.Output(OutputStream.STDOUT, "Everything is up to date."))
        }
        emitAll(executor.execute(plan))
    }
}
