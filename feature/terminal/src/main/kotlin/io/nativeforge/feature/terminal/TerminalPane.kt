package io.nativeforge.feature.terminal

import android.app.Activity
import android.content.Context
import android.graphics.Color
import android.os.Build
import android.util.TypedValue
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowInsets
import android.view.inputmethod.InputMethodManager
import android.widget.LinearLayout
import com.termux.terminal.KeyHandler
import com.termux.terminal.TerminalSession
import com.termux.view.TerminalView
import kotlin.math.roundToInt

/**
 * The terminal view with its extra keys, sticky CTRL/ALT, pinch zoom and keyboard handling,
 * shared by [ConsoleActivity] and [TerminalSessionsActivity]. It types into whichever session
 * [currentSession] returns.
 */
internal class TerminalPane(
    private val activity: Activity,
    initialFontSizeSp: Int?,
    private val currentSession: () -> TerminalSession?,
    /** Enter pressed in [session] after its process ended; return true when handled. */
    private val onEnterAfterExit: (session: TerminalSession) -> Boolean,
) {
    /** Whole sp, as in Settings; pinch zoom steps it by one. */
    var fontSizeSp = (initialFontSizeSp ?: ConsoleRequest.defaultFontSize(activity.resources.configuration.smallestScreenWidthDp))
        .coerceIn(ConsoleRequest.FONT_SIZES)
        private set

    val terminalView: TerminalView = TerminalView(activity, null).apply {
        setTextSize(fontSizePx(fontSizeSp))
        setBackgroundColor(Color.BLACK)
        keepScreenOn = true
        isFocusable = true
        isFocusableInTouchMode = true
        setTerminalViewClient(ViewClient())
    }

    private val extraKeys = ExtraKeysBar(
        activity,
        onToggleCtrl = { ctrlActive = !ctrlActive },
        onToggleAlt = { altActive = !altActive },
        onKey = ::sendExtraKey,
    )
    private var ctrlActive = false
        set(value) {
            field = value
            extraKeys.setModifiers(value, altActive)
        }
    private var altActive = false
        set(value) {
            field = value
            extraKeys.setModifiers(ctrlActive, value)
        }

    /** Sets the activity's content: the [above] rows, the terminal, then the extra keys. */
    fun setContent(vararg above: View) {
        val root = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.BLACK)
            above.forEach { addView(it, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)) }
            addView(terminalView, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
            addView(extraKeys, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        }
        activity.setContentView(root)
        fitSystemBarsAndKeyboard(root)
        terminalView.requestFocus()
    }

    /** Shows [session]; its process starts here the first time, once the view has a size. */
    fun attach(session: TerminalSession) {
        terminalView.attachSession(session)
        terminalView.onScreenUpdated()
        terminalView.invalidate()
    }

    fun onScreenUpdated() = terminalView.onScreenUpdated()

    fun setFontSize(sp: Int) {
        val size = sp.coerceIn(ConsoleRequest.FONT_SIZES)
        if (size == fontSizeSp) return
        fontSizeSp = size
        terminalView.setTextSize(fontSizePx(size))
    }

    fun showKeyboard() {
        terminalView.requestFocus()
        (activity.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager)
            .showSoftInput(terminalView, InputMethodManager.SHOW_IMPLICIT)
    }

    /**
     * Exported apps target a current API level, where Android 15 draws behind the system bars
     * and stops resizing for the keyboard: from Android 11 on, pad for both explicitly. Older
     * versions keep the default layout inside the bars and the manifest's adjustResize.
     */
    private fun fitSystemBarsAndKeyboard(root: ViewGroup) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return
        activity.window.setDecorFitsSystemWindows(false)
        root.setOnApplyWindowInsetsListener { view, insets ->
            val bars = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
            val ime = insets.getInsets(WindowInsets.Type.ime())
            view.setPadding(bars.left, bars.top, bars.right, maxOf(bars.bottom, ime.bottom))
            WindowInsets.CONSUMED
        }
    }

    private fun fontSizePx(sp: Int): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, sp.toFloat(), activity.resources.displayMetrics).roundToInt()

    private fun sendExtraKey(key: ExtraKey) {
        val session = currentSession() ?: return
        when (key) {
            is ExtraKey.Text -> session.write(key.text)
            is ExtraKey.Code -> {
                val emulator = session.emulator ?: return
                val code = KeyHandler.getCode(key.keyCode, 0, emulator.isCursorKeysApplicationMode, emulator.isKeypadApplicationMode)
                code?.let(session::write)
            }
        }
        terminalView.requestFocus()
    }

    private inner class ViewClient : TerminalViewClientBase() {
        override fun onSingleTapUp(e: MotionEvent) = showKeyboard()

        override fun onScale(scale: Float): Float {
            // Below one step, keep accumulating; after a step (or at either end), start afresh.
            if (!TerminalFontSize.isStep(scale)) return scale
            val size = TerminalFontSize.afterPinch(fontSizeSp, scale)
            if (size != fontSizeSp) {
                setFontSize(size)
                ConsoleContract.onFontSizeChanged?.invoke(size)
            }
            return 1.0f
        }

        override fun readControlKey(): Boolean = ctrlActive
        override fun readAltKey(): Boolean = altActive

        // Once the process has exited, Enter closes it. Hardware keyboards and some soft
        // keyboards send a key event; others commit "\n", which arrives as a code point.
        override fun onKeyDown(keyCode: Int, e: KeyEvent, session: TerminalSession): Boolean =
            (keyCode == KeyEvent.KEYCODE_ENTER || keyCode == KeyEvent.KEYCODE_NUMPAD_ENTER) && enterAfterExit(session)

        override fun onCodePoint(codePoint: Int, ctrlDown: Boolean, session: TerminalSession): Boolean {
            // Sticky modifiers apply to a single key press, as on Termux's extra keys.
            ctrlActive = false
            altActive = false
            return (codePoint == '\r'.code || codePoint == '\n'.code) && enterAfterExit(session)
        }

        private fun enterAfterExit(session: TerminalSession): Boolean = !session.isRunning && onEnterAfterExit(session)
    }
}
