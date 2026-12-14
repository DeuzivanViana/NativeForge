package io.nativeforge.core.project.widget

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.runBlocking
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNull
import kotlin.test.assertTrue

class ProjectWidgetsTest {
    private val appFiles: File = Files.createTempDirectory("nf-widgets-app").toFile()
    private val workspace = File(appFiles, "projects").apply { mkdirs() }
    private val shared: File = Files.createTempDirectory("nf-widgets-shared").toFile().canonicalFile
    private val repository = FileSystemProjectRepository(
        workspaceRoot = workspace,
        linkedProjectsFile = File(appFiles, "linked-projects.json"),
        externalBuildRoot = File(appFiles, "external-builds"),
    )
    private val bindings = WidgetBindings(File(appFiles, "widgets.json"))
    private val widgets = ProjectWidgets(bindings, repository)

    private fun create(name: String, parent: File? = null): Project = runBlocking {
        (repository.create(name, ProjectTemplates.all.first(), parent = parent) as Outcome.Success).value
    }

    @Test
    fun `an unbound widget asks for a project`() = runBlocking<Unit> {
        assertIs<WidgetTarget.Unbound>(widgets.target(4))
    }

    @Test
    fun `a workspace project resolves to its current files`() = runBlocking<Unit> {
        val project = create("hello")
        assertTrue(widgets.bind(4, project))
        val target = assertIs<WidgetTarget.Ready>(widgets.target(4))
        assertEquals(project.root.canonicalFile, target.project.root.canonicalFile)
    }

    @Test
    fun `an external project resolves while its folder is opened`() = runBlocking<Unit> {
        val project = create("tool", parent = shared)
        assertTrue(widgets.bind(9, project))
        assertIs<WidgetTarget.Ready>(widgets.target(9))

        repository.forget(project)
        val missing = assertIs<WidgetTarget.Missing>(widgets.target(9))
        assertEquals(project.key, missing.key)
    }

    @Test
    fun `a deleted project shows as missing, not as another project`() = runBlocking<Unit> {
        val project = create("gone")
        widgets.bind(2, project)
        repository.delete(project)
        assertIs<WidgetTarget.Missing>(widgets.target(2))
    }

    @Test
    fun `keys that the repository would not open are never bound`() = runBlocking<Unit> {
        val outside = File(shared, "evil").apply { mkdirs() }
        File(outside, "nativeforge.json").writeText("""{"name":"evil"}""")
        val fake = Project(outside, create("real").config.copy(name = "evil"))
        // A workspace-style key that walks out of the workspace.
        assertEquals(false, widgets.bindKey(3, "../" + outside.relativeTo(appFiles).path))
        // An absolute path the user never opened.
        assertEquals(false, widgets.bindKey(3, outside.path))
        assertEquals(false, widgets.bind(3, fake.copy(location = io.nativeforge.core.project.model.ProjectLocation.EXTERNAL)))
        assertNull(bindings.projectFor(3))
    }

    @Test
    fun `widgets of a project are listed for refreshing`() = runBlocking<Unit> {
        val a = create("alpha")
        val b = create("beta")
        widgets.bind(1, a)
        widgets.bind(2, b)
        widgets.bind(3, a)
        assertEquals(setOf(1, 3), widgets.widgetsOf(a))
    }
}
