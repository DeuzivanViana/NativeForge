package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.BuildType
import io.nativeforge.core.project.model.Project
import java.io.File

/**
 * Build systems that report their programs and run tests (CMake, Meson): what "Choose program
 * to run" and "Run tests" need, in one place for the app.
 */
object ProgramTargets {

    fun supports(kind: BuildSystemKind): Boolean = kind == BuildSystemKind.CMAKE || kind == BuildSystemKind.MESON

    /** The debug build folder the programs and tests of [project] are in. */
    fun buildDirectory(project: Project, buildType: BuildType = BuildType.DEBUG): File = when (project.config.buildSystem) {
        BuildSystemKind.MESON -> MesonBuildSystem.buildDirectory(project, buildType)
        else -> CMakeBuildSystem.buildDirectory(project, buildType)
    }

    /** The folder "Run tests" builds [project] in and runs its tests from. Blocking I/O. */
    fun testBuildDirectory(project: Project): File = when (project.config.buildSystem) {
        BuildSystemKind.CMAKE -> CMakeBuildSystem.testBuildDirectory(project)
        else -> buildDirectory(project)
    }

    /** The programs of the last configure of [project], or null when it was not configured yet. */
    fun programs(project: Project): List<CMakeProgram>? = when (project.config.buildSystem) {
        BuildSystemKind.MESON -> MesonIntrospection.programs(buildDirectory(project))
        BuildSystemKind.CMAKE -> CMakeFileApi.programs(buildDirectory(project))
        else -> null
    }

    /**
     * The command that runs the tests of [request]'s project in [buildDir] (CTest, or
     * `meson test`), or null when the build system has none or Meson is not installed.
     */
    fun testCommand(request: BuildRequest, buildDir: File): List<String>? = when (request.project.config.buildSystem) {
        BuildSystemKind.CMAKE -> CMakeBuildSystem.testCommand(request.toolchain, buildDir, request.parallelJobs)
        BuildSystemKind.MESON -> MesonBuildSystem.mesonScript(request)?.let { MesonBuildSystem.testCommand(request.toolchain, it, buildDir, request.parallelJobs) }
        else -> null
    }
}
