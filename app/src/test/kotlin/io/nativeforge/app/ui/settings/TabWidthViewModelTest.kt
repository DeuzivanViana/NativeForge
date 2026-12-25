package io.nativeforge.app.ui.settings

import androidx.test.core.app.ApplicationProvider
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.settings.SettingsRepository
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.common.coroutines.DispatcherProvider
import io.nativeforge.core.common.text.Indent
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.ProjectIndentation
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectTemplates
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.advanceUntilIdle
import kotlinx.coroutines.test.resetMain
import kotlinx.coroutines.test.runTest
import kotlinx.coroutines.test.setMain
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import java.nio.file.Files
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue

@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class TabWidthViewModelTest {
    private val dispatcher = StandardTestDispatcher()
    private val dispatchers = object : DispatcherProvider {
        override val io = dispatcher
        override val default = dispatcher
    }
    private val application = ApplicationProvider.getApplicationContext<NativeForgeApplication>()
    private val settings = SettingsRepository(application)
    private val root = Files.createTempDirectory("nf-tab-width").toFile()

    /** Its projects are made with 4 spaces, as those from before the setting changed. */
    private val projects = FileSystemProjectRepository(File(root, "projects"), dispatchers = dispatchers)

    @Before
    fun setUp() {
        UncaughtErrors.printInsteadOfExit()
        Dispatchers.setMain(dispatcher)
    }

    @After
    fun tearDown() {
        Dispatchers.resetMain()
        root.deleteRecursively()
    }

    private fun viewModel() = TabWidthViewModel(settings, projects, application.container.strings, dispatchers)

    private suspend fun project(name: String) = projects.create(name, ProjectTemplates.all.first()).getOrNull()!!

    private fun widths(project: Project): Set<Int> = ProjectIndentation.sourceFiles(project.root)
        .mapNotNull { Indent.detectWidth(it.readText().lineSequence()) }.toSet()

    @Test
    fun `a new width reaches every existing project once confirmed`() = runTest(dispatcher) {
        val existing = listOf(project("One"), project("Two"))
        val locked = project("Locked").let { projects.saveConfig(it, it.config.copy(readOnly = true)).getOrNull()!! }
        assertEquals(setOf(4), widths(existing.first()))
        val viewModel = viewModel()

        viewModel.select(2)
        assertEquals(2, settings.settings.value.editor.tabWidth)
        advanceUntilIdle()
        assertEquals(TabWidthApply.Asking(2), viewModel.state.value)
        assertEquals(setOf(4), widths(existing.first()), "nothing changes before the answer")

        viewModel.applyToProjects()
        assertIs<TabWidthApply.Working>(viewModel.state.value)
        advanceUntilIdle()

        existing.forEach { assertEquals(setOf(2), widths(it), it.name) }
        assertEquals(setOf(4), widths(locked))
        val summary = assertIs<TabWidthApply.Done>(viewModel.state.value).summary
        assertTrue("in 2 projects" in summary && "Locked" in summary, summary)
    }

    @Test
    fun `saying no keeps the projects and the new width`() = runTest(dispatcher) {
        val existing = project("One")
        val viewModel = viewModel()
        viewModel.select(2)
        advanceUntilIdle()
        viewModel.dismiss()
        viewModel.applyToProjects()
        advanceUntilIdle()
        assertEquals(TabWidthApply.Idle, viewModel.state.value)
        assertEquals(setOf(4), widths(existing))
        assertEquals(2, settings.settings.value.editor.tabWidth)
    }

    @Test
    fun `there is no question without projects or without a change`() = runTest(dispatcher) {
        val viewModel = viewModel()
        viewModel.select(2)
        advanceUntilIdle()
        assertEquals(TabWidthApply.Idle, viewModel.state.value)

        project("One")
        viewModel.select(2)
        advanceUntilIdle()
        assertEquals(TabWidthApply.Idle, viewModel.state.value)
    }
}
