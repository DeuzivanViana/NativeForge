package io.nativeforge.app.ui.workspace

import io.nativeforge.app.R
import io.nativeforge.app.settings.AppSettings
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.project.ProjectIndentation
import io.nativeforge.feature.editor.EditorDocument
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

/** Gives code that already exists the project's tab width: the focused file or the whole project. */
internal class WorkspaceIndentation(private val host: WorkspaceHost, private val settings: StateFlow<AppSettings>) {
    private val strings get() = host.strings
    private val width get() = host.state.value.tabWidth(settings.value.editor.tabWidth)
    private var job: Job? = null

    /** Converts the focused file; lines keep everything but their indentation. */
    fun convertFile() {
        if (host.refuseIfReadOnly()) return
        val message = when (host.focusedEditor.convertIndentation(width)) {
            null -> R.string.editor_indentation_tabs
            0 -> R.string.editor_indentation_unchanged
            else -> R.string.editor_indentation_converted
        }
        host.showMessage(strings.get(message, width))
    }

    /**
     * Converts every source file of the project. Files shown in an editor are edited there (one
     * undo step, left unsaved); other files with unsaved changes are edited in memory; the rest
     * are rewritten on disk.
     */
    fun convertProject() {
        val root = host.project?.root ?: return
        if (job?.isActive == true || host.refuseIfReadOnly()) return
        val width = width
        job = host.scope.launch {
            var changed = 0
            var failed = 0
            host.whileBusy(strings.get(R.string.progress_converting_indentation)) {
                for (file in withContext(host.io) { ProjectIndentation.sourceFiles(root) }) {
                    when (convert(file, width)) {
                        true -> changed++
                        false -> Unit
                        null -> failed++
                    }
                }
            }
            val summary = if (changed == 0) strings.get(R.string.editor_indentation_project_unchanged, width)
            else strings.get(R.string.editor_indentation_project_converted, width, strings.plural(R.plurals.common_file_count, changed, changed))
            host.showMessage(if (failed > 0) strings.get(R.string.search_replaced_with_failures, summary, failed) else summary)
            if (changed > 0 && host.state.value.git != null) host.refreshGit()
        }
    }

    /** Whether [file] changed, or null when it could not be rewritten. */
    private suspend fun convert(file: File, width: Int): Boolean? {
        val path = file.path
        val controller = host.editorShowing(path)
        val document = host.documents[path]
        return when {
            controller != null && document != null -> (controller.convertIndentation(width) ?: 0) > 0
            document != null && path in host.state.value.dirtyFiles -> {
                val text = Indent.reindent(document.text(), width) ?: return false
                host.documents[path] = EditorDocument(path, text)
                host.intel.textChanged(path, text)
                true
            }
            else -> {
                val text = withContext(host.io) { runCatching { ProjectIndentation.convertFile(file, width) } }
                    .getOrElse { return null } ?: return false
                if (host.documents.remove(path) != null) host.intel.textChanged(path, text)
                true
            }
        }
    }
}
