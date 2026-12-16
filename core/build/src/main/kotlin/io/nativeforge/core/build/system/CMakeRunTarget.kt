package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.ArtifactResolution

/**
 * Picks the program a CMake or Meson build runs from the targets the tool reported
 * ([CMakeFileApi], [MesonIntrospection]).
 */
object CMakeRunTarget {

    /**
     * The program of the target named [wanted] (empty: let NativeForge pick) among [programs]
     * (null: the tool did not say), which must be of [kind] for the project's runtime.
     *
     * With no name: the only program of [kind]; else the only one that is not a test; else the
     * newest. When there was a choice, the note names the other programs.
     */
    fun resolve(programs: List<CMakeProgram>?, wanted: String, kind: ArtifactKind, tool: String = "CMake"): ArtifactResolution {
        if (programs == null) return ArtifactResolution.Unknown
        if (wanted.isNotEmpty()) {
            val program = programs.firstOrNull { it.name == wanted }
                ?: return ArtifactResolution.Failed(
                    "No $tool program target '$wanted'. " +
                        (if (programs.isEmpty()) "The project defines none." else "Programs: ${list(programs)}.") +
                        " Pick one with \"Choose program to run\".",
                )
            if (program.kind != kind) {
                return ArtifactResolution.Failed(
                    "$tool target '$wanted' is ${describe(program.kind)}, but this runtime needs ${describe(kind)}. " +
                        "Change \"Run as\" in Build settings or pick another program.",
                )
            }
            return ArtifactResolution.Found(program.file)
        }
        val candidates = programs.filter { it.kind == kind }
        val chosen = when {
            candidates.isEmpty() -> return ArtifactResolution.Unknown
            candidates.size == 1 -> return ArtifactResolution.Found(candidates.single().file)
            else -> candidates.filterNot { it.isTest }.singleOrNull()
                ?: candidates.filterNot { it.isTest }.ifEmpty { candidates }.maxBy { it.file.lastModified() }
        }
        return ArtifactResolution.Found(
            chosen.file,
            "Programs: ${list(candidates)}. Running ${chosen.name}; pick another with \"Choose program to run\".",
        )
    }

    private fun list(programs: List<CMakeProgram>) =
        programs.joinToString { if (it.isTest) "${it.name} (test)" else it.name }

    private fun describe(kind: ArtifactKind) = when (kind) {
        ArtifactKind.EXECUTABLE -> "an executable"
        ArtifactKind.SHARED_LIBRARY -> "a shared library"
    }
}
