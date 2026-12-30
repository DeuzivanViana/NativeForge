package io.nativeforge.core.export.studio

import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig

/**
 * Writes `nativeforge/project.cmake`, the part of an exported project's CMake files that depends
 * on the project. `studio-template/nativeforge/nativeforge.cmake` reads it and does the work.
 */
internal object StudioCMake {

    /** [packages]: dependencies first. [packageUrls]: folders that hold `app/bundled-packages/`, tried in order. */
    fun projectFile(project: Project, packages: List<StudioPackage>, packageUrls: List<String>): String = buildString {
        val config = project.config
        appendLine("# Written by NativeForge from the project's settings (nativeforge.json).")
        appendLine("# Change it freely: nothing writes it again.")
        appendLine()
        set("NF_RUNTIME", config.runtime.name, "How the program runs: CONSOLE, SDL2, SDL3 or NATIVE_ACTIVITY.")
        val builtIn = config.buildSystem == BuildSystemKind.SINGLE
        set("NF_BUILD_SYSTEM", if (builtIn) "BUILTIN" else config.buildSystem.name, "BUILTIN (every source below NF_SOURCE_DIR is compiled), CMAKE, MAKE, NINJA or MESON.")
        appendLine("set(NF_SOURCE_DIR ${projectPath(project.sourceDirectory.relativeTo(project.root).invariantSeparatorsPath)})")
        set("NF_TARGET", programTarget(config), "The target whose program the app starts, for CMake and Meson. Empty: the only one there is.")
        if (builtIn) {
            set("NF_LANGUAGE", config.language.name)
            set("NF_C_STANDARD", standard(config, Language.C))
            set("NF_CXX_STANDARD", standard(config, Language.CPP))
            config.precompiledHeader?.takeIf { it.isNotBlank() }?.let { appendLine("set(NF_PRECOMPILED_HEADER ${projectPath(it)})") }
        }
        if (config.buildSystem in EXTERNAL) {
            set("NF_BUILD_TARGET", config.buildTarget.trim(), "What the project's build tool is asked for, and the file it writes (empty: found by itself).")
            list("NF_BUILD_ARGUMENTS", config.buildArguments)
            set("NF_PROGRAM_FILE", if (config.buildSystem == BuildSystemKind.MESON) "" else config.artifactPath.orEmpty())
            if (config.buildSystem == BuildSystemKind.MESON) list("NF_MESON_OPTIONS", config.mesonOptions.map { (key, value) -> "$key=$value" })
        }
        list("NF_COMPILER_FLAGS", config.compilerFlags, "The project's own flags (Build settings).")
        list("NF_LINKER_FLAGS", config.linkerFlags)
        appendLine()
        appendLine("# The project's libraries: the archives that NativeForge installs, checked by their SHA-256.")
        list("NF_PACKAGE_URLS", packageUrls)
        packages.firstOrNull { it.slintArguments.isNotEmpty() }?.let { slint ->
            set("NF_SLINT_VERSION", slint.version)
            SLINT_COMPILERS[slint.version].orEmpty().forEach { (host, sha256) -> set("NF_SLINT_$host", sha256) }
        }
        packages.forEach { append(packageCall(it)) }
        appendLine()
        appendLine("# CMake variables of the project (Build settings); they win over NativeForge's.")
        appendLine("macro(nf_project_options)")
        if (config.buildSystem == BuildSystemKind.CMAKE) {
            config.cmakeOptions.forEach { (key, value) -> appendLine("  set($key ${quote(value)} CACHE STRING \"\" FORCE)") }
        }
        appendLine("endmacro()")
    }

    /** The target whose program the app starts; empty when there is only one. */
    private fun programTarget(config: ProjectConfig): String = when (config.buildSystem) {
        BuildSystemKind.CMAKE -> config.runTarget.trim().ifEmpty { config.cmakeTarget.trim() }
        BuildSystemKind.MESON -> config.runTarget.trim().ifEmpty { config.buildTarget.trim() }
        else -> ""
    }

    /** CMake targets Gradle builds, as NativeForge does; empty builds all of them. */
    fun buildTargets(config: ProjectConfig): List<String> = when (config.buildSystem) {
        BuildSystemKind.CMAKE ->
            if (config.cmakeTarget.isBlank()) emptyList()
            else listOf(config.cmakeTarget.trim(), config.runTarget.trim()).filter(String::isNotEmpty).distinct()
        else -> listOf(OWN_TARGET)
    }

    private fun packageCall(pkg: StudioPackage) = buildString {
        appendLine("nf_package(${pkg.name} # ${pkg.version}")
        pkg.archives.forEach { (architecture, archive) -> appendLine("  ${architecture.uppercase()} ${quote(archive.path)} ${archive.sha256}") }
        listOf(
            "INCLUDE_DIRS" to pkg.includeDirs,
            "LIB_DIRS" to pkg.libDirs,
            "LINK" to pkg.linkLibraries,
            "COMPILE_FLAGS" to pkg.compileFlags,
            "LINK_FLAGS" to pkg.linkFlags,
            "RUNTIME" to pkg.runtimeLibraries,
            "SLINT_ARGUMENTS" to pkg.slintArguments,
        ).filter { it.second.isNotEmpty() }.forEach { (key, values) -> appendLine("  $key ${values.joinToString(" ", transform = ::quote)}") }
        appendLine(")")
    }

    /** The standard NativeForge's built-in build passes for files of [language]. */
    private fun standard(config: ProjectConfig, language: Language): String {
        val isCpp = config.standard.startsWith("c++") || config.standard.startsWith("gnu++")
        return if (isCpp == (language == Language.CPP)) config.standard else language.defaultStandard
    }

    private fun projectPath(path: String): String {
        val clean = path.trim().removePrefix("./").trimEnd('/')
        return if (clean.isEmpty() || clean == ".") "\"\${NF_PROJECT_DIR}\"" else "\"\${NF_PROJECT_DIR}/${escape(clean)}\""
    }

    private fun StringBuilder.set(name: String, value: String, comment: String? = null) {
        comment?.let { appendLine("# $it") }
        appendLine("set($name ${quote(value)})")
    }

    private fun StringBuilder.list(name: String, values: List<String>, comment: String? = null) {
        comment?.let { appendLine("# $it") }
        appendLine("set($name" + values.joinToString("") { " " + quote(it) } + ")")
    }

    /** [value] as a quoted CMake argument, in which nothing is expanded. */
    fun quote(value: String): String = "\"${escape(value)}\""

    private fun escape(value: String): String =
        value.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace("\n", "\\n")

    /** The target of `builtin/CMakeLists.txt` and `external/CMakeLists.txt`. */
    private const val OWN_TARGET = "main"

    /** Build systems that `external/run.cmake` runs. */
    val EXTERNAL = setOf(BuildSystemKind.MAKE, BuildSystemKind.NINJA, BuildSystemKind.MESON)

    /**
     * Slint's own releases of its compiler for computers (github.com/slint-ui/slint), by version of
     * the `slint` package and CMake's name of the system. The compiler must match the library.
     */
    val SLINT_COMPILERS: Map<String, Map<String, String>> = mapOf(
        "1.19.1" to mapOf(
            "Linux-x86_64" to "f143b592e7806bae90e79bfd5ac7e2e46d35e377609ebc619cc12d627d911f95",
            "Linux-aarch64" to "4b4df158c1f935f0815239741dee8e91d1cd9f37b5d2800f65ad321b7624e610",
            "Darwin-arm64" to "79ce0286bf7bb10aab69edb68dd3505628471cccaeeae935a3bef71fe34b47a1",
            "Windows-AMD64" to "3f6e53baf675216e6f801b481014e1da6673bc66da706f373615992388361591",
        ),
    )
}
