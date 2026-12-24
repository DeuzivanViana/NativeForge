package io.nativeforge.core.project

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate

/**
 * Storage abstraction for projects. Projects live in the IDE's private workspace or, when the
 * user opened them, in any folder of the device ([io.nativeforge.core.project.model.ProjectLocation]).
 */
interface ProjectRepository {
    /** Workspace projects and the external folders the user opened that are still readable. */
    suspend fun listProjects(): List<Project>

    /**
     * Every external folder the user opened, readable or not. Without access to shared storage,
     * [listProjects] leaves some out, and Android hides files of other apps in the rest.
     */
    suspend fun openedFolders(): List<java.io.File>

    /** Opens a project by its [Project.key]: a workspace folder name or an external folder's path. */
    suspend fun open(key: String): Outcome<Project>

    /**
     * Creates a project from [template]. With [parent] null it goes into the workspace;
     * otherwise into `<parent>/<name>` on the device, which is then remembered like
     * [openFolder] does.
     */
    suspend fun create(
        name: String,
        template: ProjectTemplate,
        options: ProjectOptions = template.defaultOptions(),
        parent: java.io.File? = null,
    ): Outcome<Project>

    suspend fun saveConfig(project: Project, config: ProjectConfig): Outcome<Project>

    /**
     * Copies [project]'s source (what [SourceArchive] would pack: no build output, no `.git`,
     * no compiled files or links) into a new workspace project called [name]. A copy of a
     * project that is not trusted yet is not trusted either.
     */
    suspend fun duplicate(project: Project, name: String): Outcome<Project>

    /** A free, valid name to suggest for a copy of [project]: "Name copy", "Name copy 2"... */
    fun copyName(project: Project): String

    /**
     * Reads `nativeforge.json` of an open [project] again, so edits made to the file (in the
     * editor, the terminal, git) take effect without reopening it. Keeps the folder, location
     * and build folder; fails with the parse error when the file is invalid. Called on demand
     * (before a build or run), never from a background watcher.
     */
    suspend fun reload(project: Project): Outcome<Project>

    /**
     * Deletes a workspace project's folder. External projects are never deleted by the IDE;
     * use [forget] for them.
     */
    suspend fun delete(project: Project): Outcome<Unit>

    /**
     * Opens a folder anywhere on the device as a project, where it stays: files are edited in
     * place and builds go to private storage. A `nativeforge.json` is written into the folder
     * (detected from its files when missing). The folder is remembered for [listProjects].
     */
    suspend fun openFolder(directory: java.io.File): Outcome<Project>

    /** Removes an external project from the list and deletes its private build files; its folder is untouched. */
    suspend fun forget(project: Project): Outcome<Unit>

    /**
     * Folder a new project called [name] would use, or a validation error. Used to clone
     * a repository straight into the workspace.
     */
    fun directoryFor(name: String): Outcome<java.io.File>

    /**
     * Turns a folder created by [directoryFor] (for example a cloned repository) into a
     * project. A `nativeforge.json` it already contains is kept; otherwise the build system,
     * language and libraries are detected from its files.
     */
    suspend fun importDirectory(directory: java.io.File): Outcome<Project>

    /**
     * [importDirectory] for a folder the app has just filled (a clone, a copy). When it cannot
     * become a project it is deleted: it would not be listed, yet its name would be taken.
     */
    suspend fun importNewDirectory(directory: java.io.File): Outcome<Project>

    /**
     * Turns clones whose import failed or was interrupted into projects. They are in the
     * workspace without a `nativeforge.json`, so nothing lists them. Returns the recovered ones.
     */
    suspend fun recoverImports(): List<Project>
}
