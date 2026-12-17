package io.nativeforge.app.ui.workspace

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.app.intel.CodeIntelService
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.ProjectConfig
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import java.io.File
import java.nio.file.Files

/**
 * A [WorkspaceHost] for testing one workspace part: records what the part asked the view model
 * to do (messages, opened files, refreshes, moves) and saves documents straight to disk.
 * Needs Robolectric for the app's string resources.
 */
internal class FakeWorkspaceHost(
    override val scope: CoroutineScope,
    override val io: CoroutineDispatcher,
    root: File = Files.createTempDirectory("nf-workspace").toFile(),
) : WorkspaceHost {
    override val strings = AppStrings(ApplicationProvider.getApplicationContext())
    override val state = MutableStateFlow(WorkspaceUiState(project = Project(root, ProjectConfig(name = "demo"))))
    override val documents = LinkedHashMap<String, EditorDocument>()
    override val editor = CodeEditorController()
    override val splitEditor = CodeEditorController()
    override val focusedEditor get() = editor
    override val intel = CodeIntelService(scope)

    val root: File get() = state.value.project!!.root
    val messages = mutableListOf<String>()
    val opened = mutableListOf<File>()
    val moved = mutableListOf<Pair<String, String>>()
    val deleted = mutableListOf<String>()
    var fileRefreshes = 0
    var gitRefreshes = 0
    var saveAlls = 0
    var reloads = 0

    override fun showMessage(message: String) {
        messages += message
        state.update { it.copy(message = message) }
    }

    override fun openFile(file: File, inSplit: Boolean) {
        opened += file
    }

    /** Records the file like [openFile] and shows it in the matching editor, as the view model does. */
    override suspend fun showFile(file: File, inSplit: Boolean): CodeEditorController? {
        opened += file
        if (!file.isFile) return null
        val document = documents.getOrPut(file.path) { EditorDocument(file.path, file.readText()) }
        return (if (inSplit) splitEditor else editor).also { it.open(document) }
    }

    override fun refreshFiles() {
        fileRefreshes++
    }

    override fun refreshGit() {
        gitRefreshes++
    }

    override suspend fun save(path: String) {
        val document = documents[path] ?: return
        if (path !in state.value.dirtyFiles) return
        File(path).writeText(document.text())
        state.update { it.copy(dirtyFiles = it.dirtyFiles - path) }
    }

    override suspend fun saveAll() {
        saveAlls++
        documents.keys.toList().forEach { save(it) }
    }

    override fun reloadOpenDocuments() {
        reloads++
    }

    override fun onMoved(from: String, to: String) {
        moved += from to to
    }

    override fun onDeleted(path: String) {
        deleted += path
    }

    /** Turns the open project's read-only mode on or off (in memory only). */
    fun setReadOnly(readOnly: Boolean) {
        state.update { it.copy(project = it.project?.let { p -> p.copy(config = p.config.copy(readOnly = readOnly)) }) }
    }

    /** A file of the project with [text], open with unsaved changes when [dirty]. */
    fun write(relativePath: String, text: String, open: Boolean = false, dirty: Boolean = false): File {
        val file = File(root, relativePath).apply { parentFile?.mkdirs(); writeText(text) }
        if (open || dirty) documents[file.path] = EditorDocument(file.path, text)
        if (dirty) state.update { it.copy(dirtyFiles = it.dirtyFiles + file.path) }
        return file
    }

    /** Replaces the text of an open document, as typing would, and marks it unsaved. */
    fun type(file: File, text: String) {
        documents[file.path] = EditorDocument(file.path, text)
        state.update { it.copy(dirtyFiles = it.dirtyFiles + file.path) }
    }

    companion object {
        /**
         * A host whose work runs on [test]'s scheduler, so `advanceUntilIdle()` runs it. Not
         * `backgroundScope`, whose tasks `advanceUntilIdle()` leaves alone, nor [test] itself,
         * which would wait at the end for clangd watchers that never finish.
         */
        fun inTest(test: TestScope, root: File = Files.createTempDirectory("nf-workspace").toFile()): FakeWorkspaceHost {
            val dispatcher = StandardTestDispatcher(test.testScheduler)
            return FakeWorkspaceHost(CoroutineScope(SupervisorJob() + dispatcher), dispatcher, root)
        }
    }
}
