package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.core.project.tree.ProjectFiles
import io.nativeforge.core.project.tree.ProjectTree
import io.nativeforge.core.project.tree.ProjectWatcher
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/** The explorer: the file tree, open folders, and creating, renaming and deleting files. */
internal class WorkspaceFiles(private val host: WorkspaceHost) {
    private val state get() = host.state
    private val strings get() = host.strings

    /** Files made outside the explorer (terminal, git, a Makefile) show up on their own. */
    fun watch() {
        val project = host.project ?: return
        host.scope.launch {
            runCatching {
                ProjectWatcher(project.root).changes().flowOn(host.io).collect { refresh() }
            }
        }
    }

    fun refresh() {
        val project = host.project ?: return
        host.scope.launch {
            val expanded = state.value.expandedDirs
            val nodes = withContext(host.io) { ProjectTree.list(project.root, expanded) }
            state.update { it.copy(files = nodes) }
            host.refreshGit()
        }
    }

    fun toggleDirectory(relativePath: String) {
        val opening = relativePath !in state.value.expandedDirs
        state.update { it.copy(expandedDirs = if (opening) it.expandedDirs + relativePath else it.expandedDirs - relativePath) }
        // The explorer reads folders when they open (see ProjectTree).
        if (opening) refresh()
    }

    fun collapseAll() = state.update { it.copy(expandedDirs = emptySet()) }

    /** Every file of the project, for "Go to file" (the explorer only lists open folders). */
    suspend fun allFiles(): List<FileNode> {
        val project = host.project ?: return emptyList()
        return withContext(host.io) { ProjectTree.listAll(project.root).filterNot { it.isDirectory } }
    }

    fun createFile(relativePath: String) {
        if (host.refuseIfReadOnly()) return
        val project = host.project ?: return
        val file = ProjectFiles.newEntry(project.root, relativePath) ?: return host.showMessage(strings.get(R.string.explorer_invalid_file_name))
        host.scope.launch {
            withContext(host.io) {
                file.parentFile?.mkdirs()
                if (!file.exists()) file.writeText("")
            }
            refresh()
            host.openFile(file)
        }
    }

    fun createFolder(relativePath: String) {
        if (host.refuseIfReadOnly()) return
        val project = host.project ?: return
        val dir = ProjectFiles.newEntry(project.root, relativePath) ?: return host.showMessage(strings.get(R.string.explorer_invalid_folder_name))
        host.scope.launch {
            withContext(host.io) { dir.mkdirs() }
            val rel = dir.relativeTo(project.root).invariantSeparatorsPath
            state.update { it.copy(expandedDirs = it.expandedDirs + ProjectFiles.parents(rel) + rel) }
            refresh()
        }
    }

    /** Renames a file or folder in place; open editors follow the new path. */
    fun rename(file: File, newName: String) {
        if (host.refuseIfReadOnly()) return
        val project = host.project ?: return
        val name = newName.trim()
        if (!ProjectFiles.isValidName(name)) return host.showMessage(strings.get(R.string.explorer_invalid_name))
        val target = File(file.parentFile, name)
        if (ProjectFiles.newEntry(project.root, target.relativeTo(project.root).path) == null) {
            return host.showMessage(strings.get(R.string.explorer_invalid_name))
        }
        host.scope.launch {
            host.saveAll()
            val moved = withContext(host.io) { !target.exists() && file.renameTo(target) }
            if (!moved) return@launch host.showMessage(strings.get(R.string.explorer_rename_failed, file.name))
            host.onMoved(file.path, target.path)
            refresh()
        }
    }

    /** Deletes a file or folder (with its contents) and closes its editors. */
    fun delete(file: File) {
        if (host.refuseIfReadOnly()) return
        val project = host.project ?: return
        if (file.canonicalFile == project.root.canonicalFile || file.name == ProjectConfig.FILE_NAME) {
            return host.showMessage(strings.get(R.string.explorer_cannot_delete, file.name))
        }
        host.scope.launch {
            // Links are removed, never followed out of the project.
            val deleted = withContext(host.io) { SafeFiles.deleteTree(file) }
            if (!deleted) host.showMessage(strings.get(R.string.explorer_delete_failed, file.name))
            host.onDeleted(file.path)
            refresh()
        }
    }
}
