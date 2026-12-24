package io.nativeforge.core.project

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.Project
import kotlinx.serialization.Serializable
import java.io.File

/**
 * Projects whose files came from outside the IDE: a cloned repository, a copied folder or a
 * folder of the device opened in place. Building one runs its build scripts (CMakeLists.txt,
 * Makefile, build.ninja) and the compiler flags of its `nativeforge.json` with the IDE's own
 * permissions, so the first build waits until the user says they trust it.
 *
 * Only *untrusted* roots are recorded, so projects made from templates and projects that
 * existed before this check need no confirmation. The list lives in the app's private
 * storage, never in the project, so a repository cannot mark itself trusted.
 */
class ProjectTrust(private val file: File) {
    private val lock = Any()

    /** False only for a project marked by [markUntrusted] and not confirmed with [trust] since. */
    fun isTrusted(root: File): Boolean = synchronized(lock) { key(root) !in read() }

    /** Records [root] as a project from outside; its next build asks first. */
    fun markUntrusted(root: File) = synchronized(lock) {
        val paths = read()
        val key = key(root)
        if (key !in paths) write(paths + key)
    }

    /** The user confirmed they trust [root] (or the IDE made it): builds run without asking. */
    fun trust(root: File) = synchronized(lock) {
        val paths = read()
        val key = key(root)
        if (key in paths) write(paths - key)
    }

    private fun key(root: File): String = runCatching { root.canonicalPath }.getOrElse { root.absolutePath }

    private fun read(): Set<String> = runCatching {
        ProjectJson.decodeFromString(UntrustedProjects.serializer(), file.readText()).paths.toSet()
    }.getOrDefault(emptySet())

    /**
     * Atomic: [read] treats an unreadable list as empty, so a half-written file (the app killed
     * mid-write, a full disk) would silently trust every project from outside.
     */
    private fun write(paths: Set<String>) {
        SafeFiles.writeTextAtomically(file, ProjectJson.encodeToString(UntrustedProjects.serializer(), UntrustedProjects(paths.sorted())))
    }

    companion object {
        /** Shown when a build of an untrusted project is refused without the user's confirmation. */
        const val UNTRUSTED_MESSAGE =
            "This project came from outside NativeForge (cloned, copied or opened from a folder). " +
                "Building it runs its build scripts and compiler flags with NativeForge's permissions: " +
                "open it in the editor and confirm that you trust it before building."

        /**
         * What a build of [project] will run or change besides compiling its sources, for the
         * confirmation dialog: build scripts, custom flags and packages to install.
         */
        fun risks(project: Project): List<String> = buildList {
            val config = project.config
            config.buildSystem.scriptFile?.let { script ->
                val what = when (config.buildSystem) {
                    BuildSystemKind.CMAKE -> "CMake runs $script and every script it includes (it can run any command)"
                    BuildSystemKind.MESON -> "Meson runs $script and every file it includes (it can run any command)"
                    else -> "${config.buildSystem.displayName} runs the commands written in $script"
                }
                add(what)
            }
            if (config.compilerFlags.isNotEmpty()) add("Compiler flags: " + shorten(config.compilerFlags))
            if (config.linkerFlags.isNotEmpty()) add("Linker flags: " + shorten(config.linkerFlags))
            if (config.buildArguments.isNotEmpty()) add("Build arguments: " + shorten(config.buildArguments))
            if (config.buildSystem == BuildSystemKind.CMAKE) {
                val presets = listOf(config.cmakePreset, config.cmakeReleasePreset).filter(String::isNotBlank).distinct()
                if (presets.isNotEmpty()) add("CMake presets (they set flags, variables and the environment): " + shorten(presets))
            }
            if (config.cmakeOptions.isNotEmpty()) add("CMake options: " + shorten(config.cmakeOptions.map { (k, v) -> "-D$k=$v" }))
            if (config.mesonOptions.isNotEmpty()) add("Meson options: " + shorten(config.mesonOptions.map { (k, v) -> "-D$k=$v" }))
            val targets = when (config.buildSystem) {
                BuildSystemKind.SINGLE -> emptyList()
                BuildSystemKind.CMAKE -> listOf(config.cmakeTarget, config.runTarget)
                BuildSystemKind.MESON -> listOf(config.buildTarget, config.runTarget)
                else -> listOf(config.buildTarget)
            }.filter(String::isNotBlank).distinct()
            if (targets.isNotEmpty()) add("Build targets: " + shorten(targets))
            config.artifactPath?.takeIf { it.isNotBlank() && config.buildSystem != BuildSystemKind.SINGLE }?.let {
                add("Runs the program file: " + shorten(listOf(it)))
            }
            if (config.packages.isNotEmpty()) add("Installs packages: " + shorten(config.packages))
            add("The program itself runs with NativeForge's permissions")
        }

        /**
         * One readable line. The dialog scrolls, so the limit is generous, and what is cut is
         * announced: padding must not push a dangerous flag out of sight unnoticed.
         */
        private fun shorten(items: List<String>, max: Int = 2_000): String {
            val text = DisplayText.visible(items.joinToString(" "))
            return if (text.length > max) text.take(max) + "… (${text.length - max} more characters not shown; read nativeforge.json)" else text
        }
    }
}

@Serializable
internal data class UntrustedProjects(val paths: List<String> = emptyList())
