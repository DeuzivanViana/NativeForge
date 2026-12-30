package io.nativeforge.buildlogic

import org.gradle.api.DefaultTask
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.tasks.InputFile
import org.gradle.api.tasks.OutputDirectory
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction

/**
 * Puts `studio-template.zip` into a folder of the app's assets. The Zip task cannot be that source itself:
 * its `destinationDirectory` is no declared output, so Gradle would not run it before the assets are merged.
 */
abstract class StudioTemplateTask : DefaultTask() {
    @get:InputFile
    @get:PathSensitive(PathSensitivity.NAME_ONLY)
    abstract val template: RegularFileProperty

    @get:OutputDirectory
    abstract val outputDirectory: DirectoryProperty

    @TaskAction
    fun copy() {
        val source = template.get().asFile
        source.copyTo(outputDirectory.file(source.name).get().asFile, overwrite = true)
    }
}
