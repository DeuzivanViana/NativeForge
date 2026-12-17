package io.nativeforge.app.cli

import io.nativeforge.app.di.AppContainer
import io.nativeforge.core.build.BuildExecutor
import io.nativeforge.core.build.BuildService
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.toolchain.ClangToolchain
import io.nativeforge.core.usecases.BuildProjectUseCase
import io.nativeforge.core.usecases.CheckExamplesUseCase
import io.nativeforge.core.usecases.ExampleRunCheck
import io.nativeforge.core.usecases.ManagedProjectPackages
import io.nativeforge.core.usecases.RunCheck
import kotlinx.coroutines.runBlocking
import java.io.File
import kotlin.system.exitProcess

/**
 * Creates, builds and starts every bundled example with the app's own code, for CI on the
 * emulator (.github/scripts/examples-smoke.sh). Like [PkgMain] it runs with `app_process` and
 * this APK as class path, with `PREFIX` set; the toolchain must be installed already.
 *
 * Usage: `ExamplesMain [--shard <index>/<count>] [template-id ...]`. Prints one line per case
 * and exits with 1 when an example failed to build or to start.
 */
object ExamplesMain {

    @JvmStatic
    fun main(args: Array<String>) {
        val code = try {
            run(args.toList())
        } catch (e: Throwable) {
            System.err.println("examples: ${e.message ?: e.javaClass.name}")
            1
        }
        System.out.flush()
        exitProcess(code)
    }

    private fun run(args: List<String>): Int = withPackageManager { layout, abi, manager ->
        val shardArg = args.indexOf("--shard").takeIf { it >= 0 }?.let { args.getOrNull(it + 1) }
        val ids = args.filterIndexed { i, arg -> !arg.startsWith("--") && (i == 0 || args[i - 1] != "--shard") }
        val (index, count) = shardArg?.split('/')?.map(String::toInt)?.let { it[0] to it[1] } ?: (0 to 1)

        val toolchain = ClangToolchain(layout, abi)
        val processes = JvmProcessRunner()
        val buildService = BuildService(BuildSystemRegistry.default(), BuildExecutor(processes))
        val buildProject = BuildProjectUseCase(ManagedProjectPackages(manager, AppContainer.BUNDLED_SOURCE_ID), toolchain, buildService::build)
        val workspace = File(layout.homeDir, "examples").apply { deleteRecursively(); mkdirs() }
        val runCheck = ExampleRunCheck(toolchain, processes)
        val check = CheckExamplesUseCase(FileSystemProjectRepository(workspace), buildProject, runCheck::check)

        val cases = CheckExamplesUseCase.shard(CheckExamplesUseCase.cases(ProjectTemplates.all, ids), index, count)
        println("Checking ${cases.size} examples (shard ${index + 1} of $count)")
        var failures = 0
        runBlocking {
            for (case in cases) {
                val result = check.check(case)
                val run = result.run
                val status = when {
                    !result.built -> "BUILD-FAILED"
                    run is RunCheck.Failed -> "RUN-FAILED"
                    run is RunCheck.Skipped || run == null -> "BUILT"
                    else -> "PASSED"
                }
                if (status.endsWith("FAILED")) failures++
                println("$status ${case.name} (${result.durationMillis / 1000} s)${run?.let { ": " + it.detail }.orEmpty()}")
                if (!result.built) result.log.forEach { println("    $it") }
                // Each example's build folder is large; the next one needs the space more.
                File(workspace, case.name).deleteRecursively()
            }
        }
        println("Done: ${cases.size - failures} of ${cases.size} built and started as expected")
        if (failures == 0) 0 else 1
    }
}
