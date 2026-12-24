package io.nativeforge.core.project

import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.coroutines.DefaultDispatcherProvider
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.outcomeOf
import io.nativeforge.core.common.reason
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.model.ProjectLocation
import io.nativeforge.core.project.template.ProjectOptions
import io.nativeforge.core.project.template.ProjectTemplate
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.io.File
import java.io.IOException
import java.security.MessageDigest

/**
 * Stores each project as a directory under [workspaceRoot] containing a `nativeforge.json`,
 * plus external folders the user opened, remembered in [linkedProjectsFile]. External
 * projects build into [externalBuildRoot]`/<name>-<hash of the path>`.
 */
class FileSystemProjectRepository(
    private val workspaceRoot: File,
    private val dispatchers: DispatcherProvider = DefaultDispatcherProvider,
    private val linkedProjectsFile: File = File(workspaceRoot, ".linked-projects.json"),
    private val externalBuildRoot: File = File(workspaceRoot, ".external-builds"),
    /** Records projects that came from outside (clones, copies, opened folders); null keeps no record. */
    private val trust: ProjectTrust? = null,
    /** Spaces per indentation step in the sources of new projects: the tab width from Settings. */
    private val tabWidth: () -> Int = { DEFAULT_TAB_WIDTH },
) : ProjectRepository {

    private val linkedMutex = Mutex()

    override suspend fun listProjects(): List<Project> = withContext(dispatchers.io) {
        val workspace = workspaceRoot.listFiles().orEmpty()
            .filter { File(it, ProjectConfig.FILE_NAME).isFile }
            .mapNotNull { readProject(it).getOrNull() }
        val external = linkedPaths()
            .map(::File)
            .filter { File(it, ProjectConfig.FILE_NAME).isFile }
            .mapNotNull { readProject(it, ProjectLocation.EXTERNAL).getOrNull() }
        (workspace + external).sortedBy { it.name.lowercase() }
    }

    override suspend fun openedFolders(): List<File> = withContext(dispatchers.io) { linkedPaths().map(::File) }

    override suspend fun open(key: String): Outcome<Project> = withContext(dispatchers.io) {
        if (key.startsWith(File.separator)) {
            val dir = File(key)
            when {
                dir.path !in linkedPaths() -> Outcome.Failure(NfError.NotFound("$key is not an opened folder"))
                !File(dir, ProjectConfig.FILE_NAME).isFile ->
                    Outcome.Failure(NfError.NotFound("$key is not available. Is the storage or SD card still there?"))
                else -> readProject(dir, ProjectLocation.EXTERNAL)
            }
        } else if (!isWorkspaceKey(key)) {
            // "../x" or "a/b" would open any folder that holds a nativeforge.json as a workspace
            // project, which skips the trust check that opened folders get.
            Outcome.Failure(NfError.NotFound("Project '$key' not found"))
        } else {
            val dir = File(workspaceRoot, key)
            if (!File(dir, ProjectConfig.FILE_NAME).isFile) {
                Outcome.Failure(NfError.NotFound("Project '$key' not found"))
            } else {
                readProject(dir)
            }
        }
    }

    override suspend fun create(name: String, template: ProjectTemplate, options: ProjectOptions, parent: File?): Outcome<Project> =
        withContext(dispatchers.io) {
            val validation = ProjectNameValidator.validate(name)
            if (validation != null) return@withContext Outcome.Failure(NfError.Validation(validation))
            if (parent != null) {
                externalFolderProblem(parent)?.let { return@withContext Outcome.Failure(NfError.Validation(it)) }
            }

            val dir = File(parent ?: workspaceRoot, name)
            if (dir.exists()) {
                return@withContext Outcome.Failure(NfError.Validation("A folder named '$name' already exists there"))
            }
            val created = outcomeOf(errorFactory = { NfError.Io("Could not create project: ${it.reason}", it) }) {
                val generated = template.generate(name, options)
                ProjectIndentation.apply(generated.files, tabWidth()).forEach { (relativePath, content) ->
                    File(dir, relativePath).apply {
                        parentFile?.mkdirs()
                        writeText(content)
                    }
                }
                generated.assets.forEach { (relativePath, asset) ->
                    val target = File(dir, relativePath).apply { parentFile?.mkdirs() }
                    asset.open().use { input -> target.outputStream().use { input.copyTo(it) } }
                }
                writeConfig(dir, generated.config)
                // Made by the IDE from a template: nothing to confirm (also clears a deleted namesake).
                trust?.trust(dir)
                Project(dir, generated.config)
            }
            // A half-written project (a full disk) would block its name without being listed.
            if (created is Outcome.Failure) SafeFiles.deleteTree(dir)
            if (parent == null || created !is Outcome.Success) return@withContext created
            remember(dir.canonicalFile)
            readProject(dir.canonicalFile, ProjectLocation.EXTERNAL)
        }

    override suspend fun saveConfig(project: Project, config: ProjectConfig): Outcome<Project> =
        withContext(dispatchers.io) {
            outcomeOf(errorFactory = { NfError.Io("Could not save project: ${it.reason}", it) }) {
                writeConfig(project.root, config)
                project.copy(config = config)
            }
        }

    override suspend fun duplicate(project: Project, name: String): Outcome<Project> = withContext(dispatchers.io) {
        val dir = when (val target = directoryFor(name)) {
            is Outcome.Failure -> return@withContext target
            is Outcome.Success -> target.value
        }
        val trusted = trust?.isTrusted(project.root) ?: true
        val copied = outcomeOf(errorFactory = { NfError.Io("Could not copy ${project.name}: ${it.reason}", it) }) {
            // Marked before any file exists, so even a half-made copy of an untrusted project never builds unasked.
            if (trusted) trust?.trust(dir) else trust?.markUntrusted(dir)
            for ((path, file) in SourceArchive.entries(project.root)) {
                file.copyTo(File(dir, path).apply { parentFile?.mkdirs() })
            }
            val config = project.config.copy(name = name)
            writeConfig(dir, config)
            Project(dir, config)
        }
        if (copied is Outcome.Failure) SafeFiles.deleteTree(dir)
        copied
    }

    override fun copyName(project: Project): String {
        val base = project.name.replace(Regex("[^A-Za-z0-9 _.-]+"), "_").trimStart(' ', '_', '.', '-').take(50).trimEnd()
            .ifEmpty { "project" } + " copy"
        val taken = { name: String -> File(workspaceRoot, name).exists() }
        if (!taken(base)) return base
        return (2..999).asSequence().map { "$base $it" }.firstOrNull { !taken(it) } ?: "$base ${System.currentTimeMillis()}"
    }

    override suspend fun reload(project: Project): Outcome<Project> = withContext(dispatchers.io) {
        val file = File(project.root, ProjectConfig.FILE_NAME)
        if (!file.isFile) {
            return@withContext Outcome.Failure(NfError.NotFound("${ProjectConfig.FILE_NAME} of ${project.name} is missing"))
        }
        outcomeOf(errorFactory = { NfError.Io("Invalid ${ProjectConfig.FILE_NAME}: ${it.reason}", it) }) {
            project.copy(config = readConfig(file))
        }
    }

    override suspend fun delete(project: Project): Outcome<Unit> = withContext(dispatchers.io) {
        if (project.isExternal) {
            return@withContext Outcome.Failure(NfError.Validation("${project.name} is a folder on the device; remove it from the list instead"))
        }
        if (project.root.canonicalFile.parentFile == workspaceRoot.canonicalFile && SafeFiles.deleteTree(project.root)) {
            Outcome.Success(Unit)
        } else {
            Outcome.Failure(NfError.Io("Could not delete ${project.root}"))
        }
    }

    override fun directoryFor(name: String): Outcome<File> {
        ProjectNameValidator.validate(name)?.let { return Outcome.Failure(NfError.Validation(it)) }
        val dir = File(workspaceRoot, name)
        if (dir.exists()) return Outcome.Failure(NfError.Validation("A project named '$name' already exists"))
        return Outcome.Success(dir)
    }

    override suspend fun importDirectory(directory: File): Outcome<Project> = withContext(dispatchers.io) {
        if (!isInWorkspace(directory) || !directory.isDirectory) {
            return@withContext Outcome.Failure(NfError.Validation("${directory.name} is not a folder of the workspace"))
        }
        outcomeOf(errorFactory = { NfError.Io("Could not import ${directory.name}: ${it.reason}", it) }) {
            // A cloned or copied folder: its build scripts are someone else's until the user says otherwise.
            trust?.markUntrusted(directory)
            val config = configFor(directory)
            writeConfig(directory, config)
            Project(directory, config)
        }
    }

    // Not cancellable: leaving the screen halfway would keep a folder that is not a project yet.
    override suspend fun importNewDirectory(directory: File): Outcome<Project> = withContext(NonCancellable + dispatchers.io) {
        val imported = importDirectory(directory)
        if (imported is Outcome.Failure && isInWorkspace(directory)) SafeFiles.deleteTree(directory)
        imported
    }

    override suspend fun recoverImports(): List<Project> = withContext(dispatchers.io) {
        workspaceRoot.listFiles().orEmpty()
            .filter { File(it, ".git").isDirectory && !File(it, ProjectConfig.FILE_NAME).exists() }
            // Marked when its import started, so a clone still being downloaded is left alone.
            .filter { trust?.isTrusted(it) == false }
            .mapNotNull { importDirectory(it).getOrNull() }
    }

    override suspend fun openFolder(directory: File): Outcome<Project> = withContext(dispatchers.io) {
        val dir = runCatching { directory.canonicalFile }.getOrElse { directory.absoluteFile }
        // A folder of the workspace is an ordinary project.
        if (dir.parentFile == workspaceRoot.canonicalFile) {
            return@withContext if (File(dir, ProjectConfig.FILE_NAME).isFile) readProject(dir) else importDirectory(dir)
        }
        externalFolderProblem(dir)?.let { return@withContext Outcome.Failure(NfError.Validation(it)) }
        val opened = outcomeOf(errorFactory = { NfError.Io("Could not open ${dir.path}: ${it.reason}", it) }) {
            // An existing nativeforge.json is kept as it is (an invalid one is reported below).
            if (!File(dir, ProjectConfig.FILE_NAME).isFile) writeConfig(dir, ProjectDetector.detect(dir, dir.name))
        }
        if (opened is Outcome.Failure) return@withContext opened
        // A folder opened for the first time holds files the IDE did not write.
        if (dir.path !in linkedPaths()) trust?.markUntrusted(dir)
        remember(dir)
        readProject(dir, ProjectLocation.EXTERNAL)
    }

    override suspend fun forget(project: Project): Outcome<Unit> = withContext(dispatchers.io) {
        if (!project.isExternal) return@withContext Outcome.Failure(NfError.Validation("${project.name} is not an opened folder"))
        linkedMutex.withLock { writeLinkedPaths(readLinkedPaths() - project.root.path) }
        SafeFiles.deleteTree(buildRootFor(project.root))
        Outcome.Success(Unit)
    }

    private fun isInWorkspace(directory: File): Boolean = directory.canonicalFile.parentFile == workspaceRoot.canonicalFile

    /** A workspace project's key is the name of a folder directly inside [workspaceRoot]. */
    private fun isWorkspaceKey(key: String): Boolean =
        key.isNotBlank() && key != "." && key != ".." && '/' !in key && '\\' !in key && '\u0000' !in key

    /** Why [dir] cannot hold an external project, or null when it can. */
    private fun externalFolderProblem(dir: File): String? {
        val canonical = runCatching { dir.canonicalFile }.getOrElse { dir.absoluteFile }
        val workspace = workspaceRoot.canonicalFile
        return when {
            !canonical.isDirectory -> "${dir.path} is not a folder, or NativeForge cannot see it. Allow access to files and try again."
            canonical == workspace || canonical.path.startsWith(workspace.path + File.separator) ->
                "${dir.path} is inside NativeForge's own project folder"
            workspace.path.startsWith(canonical.path + File.separator) -> "${dir.path} contains NativeForge's own files"
            canonical.parentFile == null -> "Choose a folder, not the root of the file system"
            !canonical.canRead() || !canonical.canWrite() ->
                "NativeForge cannot read and write ${dir.path}. Allow access to files and try again."
            else -> null
        }
    }

    /** Existing configuration of [directory] (with its folder name), or one detected from its files. */
    private fun configFor(directory: File): ProjectConfig {
        val existing = File(directory, ProjectConfig.FILE_NAME).takeIf { it.isFile }?.let { file ->
            runCatching { readConfig(file) }.getOrNull()
        }
        return existing?.copy(name = directory.name) ?: ProjectDetector.detect(directory, directory.name)
    }

    private suspend fun remember(dir: File) {
        linkedMutex.withLock {
            val paths = readLinkedPaths()
            if (dir.path !in paths) writeLinkedPaths(paths + dir.path)
        }
    }

    private suspend fun linkedPaths(): List<String> = linkedMutex.withLock { readLinkedPaths() }

    private fun readLinkedPaths(): List<String> = runCatching {
        ProjectJson.decodeFromString(LinkedProjects.serializer(), linkedProjectsFile.readText()).paths
    }.getOrDefault(emptyList())

    /** Atomic: a torn list reads as empty, which would forget every opened folder. */
    private fun writeLinkedPaths(paths: List<String>) {
        SafeFiles.writeTextAtomically(linkedProjectsFile, ProjectJson.encodeToString(LinkedProjects.serializer(), LinkedProjects(paths.distinct())))
    }

    /** Private build folder of an external project: readable name plus a hash of the path, so equal names never clash. */
    private fun buildRootFor(root: File): File {
        val digest = MessageDigest.getInstance("SHA-256").digest(root.path.toByteArray())
        val hash = digest.take(6).joinToString("") { "%02x".format(it) }
        val readable = root.name.replace(Regex("[^A-Za-z0-9_.-]"), "_").take(40).ifEmpty { "project" }
        return File(externalBuildRoot, "$readable-$hash")
    }

    private fun readProject(dir: File, location: ProjectLocation = ProjectLocation.WORKSPACE): Outcome<Project> =
        outcomeOf(errorFactory = { NfError.Io("Invalid ${ProjectConfig.FILE_NAME} in ${dir.name}: ${it.reason}", it) }) {
            val config = readConfig(File(dir, ProjectConfig.FILE_NAME))
            if (location == ProjectLocation.EXTERNAL) {
                Project(dir, config, ProjectLocation.EXTERNAL, buildRootFor(dir))
            } else {
                Project(dir, config)
            }
        }

    /**
     * The file comes with cloned and imported projects, and every project's is read whenever the
     * home screen opens: one too large to be a configuration is refused before it fills the memory.
     */
    private fun readConfig(file: File): ProjectConfig {
        requireInsideProject(file)
        if (file.length() > MAX_CONFIG_BYTES) throw IOException("the file is too large (${file.length() / 1024} KB)")
        val config = ProjectJson.decodeFromString(ProjectConfig.serializer(), file.readText())
        val name = DisplayText.withoutControls(config.name)
        return if (name == config.name) config else config.copy(name = name.ifBlank { file.absoluteFile.parentFile.name })
    }

    /** A `nativeforge.json` that is a link out of its project would be read from, and saved over, a file elsewhere. */
    private fun requireInsideProject(file: File) {
        if (SafeFiles.isSymlink(file) && SafeFiles.resolveInside(file.absoluteFile.parentFile, file.name) == null) {
            throw IOException("${file.name} is a link to a file outside the project")
        }
    }

    /**
     * Atomic, with a temporary file of its own per write: the export screen and the workspace
     * can save the file at the same moment, and with one shared `.tmp` name the second rename
     * failed and its fallback read a file that was already gone.
     */
    private fun writeConfig(dir: File, config: ProjectConfig) {
        dir.mkdirs()
        val file = File(dir, ProjectConfig.FILE_NAME)
        requireInsideProject(file)
        SafeFiles.writeTextAtomically(file, ProjectJson.encodeToString(ProjectConfig.serializer(), config))
    }

    private companion object {
        const val MAX_CONFIG_BYTES = 1024L * 1024
        const val DEFAULT_TAB_WIDTH = 4
    }
}

/** Folders outside the workspace that the user opened, as absolute canonical paths. */
@kotlinx.serialization.Serializable
internal data class LinkedProjects(val paths: List<String> = emptyList())

object ProjectNameValidator {
    private val VALID = Regex("^[A-Za-z0-9][A-Za-z0-9 _.-]{0,63}$")

    /** Returns an error message, or null when [name] is valid. */
    fun validate(name: String): String? = when {
        name.isBlank() -> "Project name must not be empty"
        !VALID.matches(name) -> "Use letters, digits, spaces, '.', '_' or '-' (max 64 characters)"
        else -> null
    }

    /**
     * A valid name for a new project made from the template [templateId] ("my_raylib",
     * "my_raylib_2", ...) that [isTaken] does not reject.
     */
    fun suggest(templateId: String, isTaken: (String) -> Boolean): String {
        val cleaned = templateId.lowercase().replace(Regex("[^a-z0-9]+"), "_").trim('_').take(40).ifEmpty { "project" }
        val base = "my_$cleaned"
        if (!isTaken(base)) return base
        return (2..999).asSequence().map { "${base}_$it" }.firstOrNull { !isTaken(it) } ?: "${base}_${System.currentTimeMillis()}"
    }
}
