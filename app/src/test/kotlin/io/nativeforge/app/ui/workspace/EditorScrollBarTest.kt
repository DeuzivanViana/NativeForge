package io.nativeforge.app.ui.workspace

import android.app.Application
import android.content.pm.ActivityInfo
import android.graphics.Bitmap
import android.graphics.Canvas
import android.os.SystemClock
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import io.github.rosemoe.sora.widget.schemes.EditorColorScheme
import io.nativeforge.app.testing.UncaughtErrors
import io.nativeforge.core.common.color.Contrast
import io.nativeforge.feature.editor.CodeEditor
import io.nativeforge.feature.editor.CodeEditorController
import io.nativeforge.feature.editor.EditorDocument
import io.nativeforge.feature.editor.EditorPreferences
import io.nativeforge.feature.editor.EditorTheme
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import io.github.rosemoe.sora.widget.CodeEditor as SoraCodeEditor

/** The scroll bars of the real editor view, drawn to a bitmap. 1 dp is 2 px. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w400dp-h600dp-xhdpi")
class EditorScrollBarTest {
    @get:Rule val compose = createEmptyComposeRule()

    @Before fun keepTestJvmAlive() = UncaughtErrors.printInsteadOfExit()

    private lateinit var view: SoraCodeEditor
    private var preferences by mutableStateOf(EditorPreferences(theme = EditorTheme.ONE_DARK))

    private fun open() {
        val controller = CodeEditorController()
        controller.open(EditorDocument("/project/notes.txt", "x\n".repeat(400) + "long ".repeat(200)))
        val application = ApplicationProvider.getApplicationContext<Application>()
        val info = ActivityInfo()
        info.name = ComponentActivity::class.java.name
        info.packageName = application.packageName
        info.applicationInfo = application.applicationInfo
        shadowOf(application.packageManager).addOrUpdateActivity(info)
        lateinit var activity: ComponentActivity
        ActivityScenario.launch(ComponentActivity::class.java).onActivity {
            activity = it
            it.setContent { CodeEditor(controller, Modifier.fillMaxSize(), preferences) }
        }
        compose.waitForIdle()
        view = find(activity.window.decorView)!!
        draw()
    }

    private fun find(from: View): SoraCodeEditor? = from as? SoraCodeEditor
        ?: (from as? ViewGroup)?.let { group -> (0 until group.childCount).firstNotNullOfOrNull { find(group.getChildAt(it)) } }

    private fun draw(): Bitmap = Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888).also { view.draw(Canvas(it)) }

    /** The editor right after a scroll, while its bars show. */
    private fun drawScrolling(): Bitmap {
        view.eventHandler.notifyScrolled()
        return draw()
    }

    private fun touch(action: Int, x: Float, y: Float) {
        val now = SystemClock.uptimeMillis()
        MotionEvent.obtain(now, now, action, x, y, 0).let { view.onTouchEvent(it); it.recycle() }
    }

    private fun color(id: Int) = view.colorScheme.getColor(id)

    @Test
    fun `both bars are 3 dp lines in the theme's color`() {
        open()
        val image = drawScrolling()
        val thumb = color(EditorColorScheme.SCROLL_BAR_THUMB)
        val vertical = view.renderer.verticalScrollBarRect
        val horizontal = view.renderer.horizontalScrollBarRect
        assertEquals(6, (image.width - 40 until image.width).count { image.getPixel(it, vertical.centerY().toInt()) == thumb })
        assertEquals(6, (image.height - 40 until image.height).count { image.getPixel(horizontal.centerX().toInt(), it) == thumb })
    }

    @Test
    fun `the bar is dark on a dark theme and follows a change to a light one`() {
        open()
        assertTrue(Contrast.luminance(color(EditorColorScheme.SCROLL_BAR_THUMB)) < 0.2)
        preferences = preferences.copy(theme = EditorTheme.LIGHT_PLUS)
        compose.waitForIdle()
        val image = drawScrolling()
        val bar = image.getPixel(image.width - 5, view.renderer.verticalScrollBarRect.centerY().toInt())
        assertEquals(color(EditorColorScheme.SCROLL_BAR_THUMB), bar)
        assertTrue(Contrast.luminance(bar) in 0.4..0.8)
    }

    @Test
    fun `the thin bar is still dragged from beside it`() {
        open()
        drawScrolling()
        val x = view.width - 9f * 2
        val y = view.renderer.verticalScrollBarRect.centerY()
        touch(MotionEvent.ACTION_DOWN, x, y)
        val held = draw()
        assertEquals(color(EditorColorScheme.SCROLL_BAR_THUMB_PRESSED), held.getPixel(held.width - 5, y.toInt()))
        touch(MotionEvent.ACTION_MOVE, x, y + 300)
        assertTrue(view.offsetY > view.scrollMaxY / 5, "scrolled to ${view.offsetY} of ${view.scrollMaxY}")
    }
}
