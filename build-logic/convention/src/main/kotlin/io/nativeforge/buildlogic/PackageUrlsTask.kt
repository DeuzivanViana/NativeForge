package io.nativeforge.buildlogic

import org.gradle.api.DefaultTask
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.OutputFile
import org.gradle.api.tasks.TaskAction

/**
 * Lists where an exported Android Studio project finds the bundled libraries: this commit in the
 * repository, the release's tag and the main branch, in that order. Every archive is checked by its
 * SHA-256, so any of them that has the file will do.
 */
abstract class PackageUrlsTask : DefaultTask() {
    /** Empty when the sources are not in a Git repository. */
    @get:Input
    abstract val commit: Property<String>

    @get:Input
    abstract val versionName: Property<String>

    @get:OutputFile
    abstract val output: RegularFileProperty

    @TaskAction
    fun write() {
        val refs = listOf(commit.get(), "v${versionName.get()}", "main").filter { it.isNotEmpty() }
        output.get().asFile.writeText(refs.joinToString("") { "$REPOSITORY/$it/app/bundled-packages\n" })
    }

    private companion object {
        const val REPOSITORY = "https://raw.githubusercontent.com/DeuzivanViana/NativeForge"
    }
}
