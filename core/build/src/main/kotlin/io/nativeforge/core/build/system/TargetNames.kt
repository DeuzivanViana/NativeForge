package io.nativeforge.core.build.system

import io.nativeforge.core.common.SafeFiles
import java.io.File

/** Checks for target names, which come from the project's `nativeforge.json`. */
internal object TargetNames {

    /** Refuses names that cmake, make or ninja would read as an option. */
    fun requireValid(vararg names: String) = names.forEach { name ->
        require(!name.trim().startsWith("-") && name.none { it.isISOControl() }) { "Not a valid target name: $name (Build settings)" }
    }

    /** The program file [name] in [buildDir]; a name such as `../../usr/bin/sh` must not run another program. */
    fun programFile(buildDir: File, name: String): File =
        requireNotNull(SafeFiles.resolveInside(buildDir, name)) { "The target's program must be inside the build folder: $name" }
}
