package io.nativeforge.app.ui.workspace

import android.app.Application
import android.content.pm.ActivityInfo
import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.Looper
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.github.rosemoe.sora.widget.CodeEditor as SoraCodeEditor
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.feature.editor.CodeEditor
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import io.nativeforge.feature.editor.EditorPreferences
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import kotlin.test.assertEquals

/** Typing in the real editor view with the tab width from Settings; `|` is the caret. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class EditorIndentationTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private val controller = CodeEditorController()
    private var preferences by mutableStateOf(EditorPreferences())
    private lateinit var view: SoraCodeEditor

    private fun open(text: String, tabWidth: Int, name: String = "main.cpp") {
        val caret = text.indexOf('|')
        val before = text.take(caret)
        preferences = EditorPreferences(tabWidth = tabWidth)
        controller.open(EditorDocument("/project/$name", text.removeRange(caret, caret + 1)))
        val application = ApplicationProvider.getApplicationContext<Application>()
        val info = ActivityInfo()
        info.name = ComponentActivity::class.java.name
        info.packageName = application.packageName
        info.applicationInfo = application.applicationInfo
        shadowOf(application.packageManager).addOrUpdateActivity(info)
        lateinit var activity: ComponentActivity
        ActivityScenario.launch(ComponentActivity::class.java).onActivity {
            activity = it
            it.setContent { CodeEditor(controller, preferences = preferences) }
        }
        compose.waitForIdle()
        view = find(activity.window.decorView)!!
        // Sora measures an edited selection with buffers it only gets when it draws.
        view.draw(Canvas(Bitmap.createBitmap(400, 400, Bitmap.Config.ARGB_8888)))
        view.setSelection(before.count { it == '\n' }, before.length - (before.lastIndexOf('\n') + 1))
    }

    private fun find(from: View): SoraCodeEditor? = from as? SoraCodeEditor
        ?: (from as? ViewGroup)?.let { group -> (0 until group.childCount).firstNotNullOfOrNull { find(group.getChildAt(it)) } }

    private fun key(code: Int) {
        view.onKeyDown(code, KeyEvent(KeyEvent.ACTION_DOWN, code))
        view.onKeyUp(code, KeyEvent(KeyEvent.ACTION_UP, code))
        settle()
    }

    private fun type(text: String) {
        text.forEach { view.commitText(it.toString()); settle() }
    }

    private fun settle() {
        shadowOf(Looper.getMainLooper()).idle()
        compose.waitForIdle()
    }

    private val shown: String get() = StringBuilder(view.text.toString()).insert(view.cursor.left, '|').toString()

    @Test
    fun `Enter indents by the tab width from Settings`() {
        open("int main() {|", tabWidth = 2)
        key(KeyEvent.KEYCODE_ENTER)
        assertEquals("int main() {\n  |", shown)
    }

    @Test
    fun `changing the setting applies to the file already open`() {
        open("int main() {|", tabWidth = 4)
        preferences = preferences.copy(tabWidth = 2)
        compose.waitForIdle()
        key(KeyEvent.KEYCODE_ENTER)
        controller.insertTab()
        assertEquals("int main() {\n    |", shown)
    }

    @Test
    fun `Backspace undoes one Tab`() {
        open("int main() {\n        |x();\n}", tabWidth = 4)
        key(KeyEvent.KEYCODE_DEL)
        assertEquals("int main() {\n    |x();\n}", shown)
        key(KeyEvent.KEYCODE_DEL)
        assertEquals("int main() {\n|x();\n}", shown)
        key(KeyEvent.KEYCODE_DEL)
        assertEquals("int main() {|x();\n}", shown)
    }

    @Test
    fun `Backspace on a blank line takes one step, not the line`() {
        open("{\n        |\n}", tabWidth = 4)
        key(KeyEvent.KEYCODE_DEL)
        assertEquals("{\n    |\n}", shown)
    }

    @Test
    fun `a class is indented while it is typed`() {
        open("class A {|}", tabWidth = 4)
        key(KeyEvent.KEYCODE_ENTER)
        type("public:")
        assertEquals("class A {\npublic:|\n}", shown)
        key(KeyEvent.KEYCODE_ENTER)
        type("int x;")
        key(KeyEvent.KEYCODE_ENTER)
        type("private:")
        key(KeyEvent.KEYCODE_ENTER)
        assertEquals("class A {\npublic:\n    int x;\nprivate:\n    |\n}", shown)
    }

    @Test
    fun `undo brings back the indentation as typed`() {
        open("class A {\n    public|\n}", tabWidth = 4)
        type(":")
        assertEquals("class A {\npublic:|\n}", shown)
        controller.undo()
        settle()
        assertEquals("class A {\n    public:|\n}", shown)
    }

    @Test
    fun `Makefiles get tabs`() {
        open("all:|", tabWidth = 4, name = "Makefile")
        key(KeyEvent.KEYCODE_ENTER)
        assertEquals("all:\n\t|", shown)
        controller.insertTab()
        assertEquals("all:\n\t\t|", shown)
    }

    @Test
    fun `the Tab button indents the selected lines`() {
        open("|a();\nb();", tabWidth = 2)
        view.setSelectionRegion(0, 0, 1, 2)
        controller.insertTab()
        assertEquals("  a();\n  b();", view.text.toString())
        controller.outdent()
        assertEquals("a();\nb();", view.text.toString())
    }

    @Test
    fun `a file can be converted to the tab width in one undo step`() {
        open("a {\n    b {\n        c;\n    }\n}|", tabWidth = 2)
        assertEquals(3, controller.convertIndentation())
        assertEquals("a {\n  b {\n    c;\n  }\n}", view.text.toString())
        controller.undo()
        assertEquals("a {\n    b {\n        c;\n    }\n}", view.text.toString())
    }

    @Test
    fun `snippets follow the tab width`() {
        open("  |", tabWidth = 2)
        controller.insertTemplate("if (¦) {\n\tx();\n}")
        assertEquals("  if (|) {\n    x();\n  }", shown)
    }

    @Test
    fun `typing the closing bracket or quote does not double it`() {
        open("|", tabWidth = 4)
        type("puts(\"a\");")
        assertEquals("puts(\"a\");|", shown)
    }

    @Test
    fun `Backspace removes an empty pair`() {
        open("f|", tabWidth = 4)
        type("(")
        assertEquals("f(|)", shown)
        key(KeyEvent.KEYCODE_DEL)
        assertEquals("f|", shown)
    }

    @Test
    fun `a brace under an if and its block`() {
        open("if (a)|", tabWidth = 2)
        key(KeyEvent.KEYCODE_ENTER)
        assertEquals("if (a)\n  |", shown)
        type("{")
        assertEquals("if (a)\n{|}", shown)
        key(KeyEvent.KEYCODE_ENTER)
        assertEquals("if (a)\n{\n  |\n}", shown)
    }
}
