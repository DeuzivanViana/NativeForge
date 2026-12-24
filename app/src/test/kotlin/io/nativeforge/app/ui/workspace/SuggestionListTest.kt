package io.nativeforge.app.ui.workspace

import android.app.Application
import android.content.pm.ActivityInfo
import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.ListView
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.github.rosemoe.sora.widget.component.EditorAutoCompletion
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.lsp.CompletionItem
import io.nativeforge.core.lsp.CompletionKind
import io.nativeforge.core.lsp.CompletionResult
import io.nativeforge.core.lsp.Position
import io.nativeforge.core.lsp.Range
import io.nativeforge.core.lsp.TextEdit
import io.nativeforge.feature.editor.CodeEditor
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import io.nativeforge.feature.editor.EditorIntelligence
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.time.Duration
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import io.github.rosemoe.sora.widget.CodeEditor as SoraCodeEditor

/** The suggestion list of the real editor view, with canned answers in place of clangd. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w400dp-h600dp-xhdpi")
class SuggestionListTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private lateinit var view: SoraCodeEditor
    private val completion get() = view.getComponent(EditorAutoCompletion::class.java)

    private fun item(label: String, name: String, detail: String?, include: String? = null) = CompletionItem(
        label = label, kind = CompletionKind.FUNCTION, detail = detail, documentation = null, sortText = null, filterText = name,
        textEdit = null, insertText = name,
        additionalTextEdits = listOfNotNull(include?.let { TextEdit(Range(Position(0, 0), Position(0, 0)), "#include $it\n") }),
    )

    private fun suggest(word: String, items: List<CompletionItem>) {
        val controller = CodeEditorController()
        controller.intelligence = object : EditorIntelligence {
            override fun completion(path: String, text: String, position: Position) = CompletionResult(false, items)
        }
        controller.open(EditorDocument("/project/main.cpp", word))
        val application = ApplicationProvider.getApplicationContext<Application>()
        val info = ActivityInfo()
        info.name = ComponentActivity::class.java.name
        info.packageName = application.packageName
        info.applicationInfo = application.applicationInfo
        shadowOf(application.packageManager).addOrUpdateActivity(info)
        lateinit var activity: ComponentActivity
        ActivityScenario.launch(ComponentActivity::class.java).onActivity {
            activity = it
            it.setContent { CodeEditor(controller, Modifier.fillMaxSize()) }
        }
        compose.waitForIdle()
        view = find(activity.window.decorView)!!
        // Sora only gets some of its measuring buffers when it draws.
        view.draw(Canvas(Bitmap.createBitmap(400, 400, Bitmap.Config.ARGB_8888)))
        view.setSelection(0, word.length)
        // Sora drops a request made before the highlighter thread delivered its first styles.
        waitUntil("the file is highlighted") { view.styles != null }
        controller.requestCompletion()
        // The answer comes from sora's completion thread and the window shows a moment later.
        waitUntil("the suggestions show") { completion.isShowing }
    }

    /** Runs the main thread's work until [condition] holds; other threads post it at their own pace. */
    private fun waitUntil(what: String, condition: () -> Boolean) {
        val deadline = System.nanoTime() + Duration.ofSeconds(10).toNanos()
        while (!condition() && System.nanoTime() < deadline) {
            Thread.sleep(20)
            shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(100))
        }
        assertTrue(condition(), "Timed out waiting until $what")
    }

    private fun find(from: View): SoraCodeEditor? = from as? SoraCodeEditor
        ?: (from as? ViewGroup)?.let { group -> (0 until group.childCount).firstNotNullOfOrNull { find(group.getChildAt(it)) } }

    private val list: ListView
        get() = (completion.popup.contentView as ViewGroup).let { root ->
            (0 until root.childCount).firstNotNullOf { root.getChildAt(it) as? ListView }
        }

    private fun row(position: Int): View = list.adapter.getView(position, null, list)

    /** The texts a row shows: kind, name with parameters, type or header. */
    private fun texts(position: Int): List<String> = (row(position) as ViewGroup).let { row ->
        (0 until row.childCount).map { row.getChildAt(it) as TextView }.filter { it.visibility == View.VISIBLE }.map { it.text.toString() }
    }

    @Test
    fun `rows show the name with its parameters, and the type or the header to include`() {
        suggest("pr", listOf(item("print(int a)", "print", "void"), item("•printf(const char *f, ...)", "printf", "int", "<stdio.h>")))
        assertEquals(listOf("f", "print(int a)", "void"), texts(0))
        assertEquals(listOf("f", "printf(const char *f, ...)", "+ <stdio.h>"), texts(1))
        assertEquals(0, completion.currentPosition)
    }

    @Test
    fun `a long signature keeps its row at the height the window is sized with`() {
        suggest("dr", listOf(item("draw(${"const char *text, ".repeat(20)}int x)", "draw", "void"), item("drop()", "drop", "void")))
        val row = row(0)
        row.measure(View.MeasureSpec.makeMeasureSpec(700, View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
        assertEquals(completion.height / 2, row.measuredHeight)
    }

    @Test
    fun `a tap inserts the suggestion and its include`() {
        suggest("pr", listOf(item("print()", "print", "void"), item("•printf()", "printf", "int", "<stdio.h>")))
        list.performItemClick(row(1), 1, 1L)
        assertEquals("#include <stdio.h>\nprintf", view.text.toString())
    }
}
