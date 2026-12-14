package io.nativeforge.app

import android.graphics.Color
import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.nativeforge.app.crash.NewCrashReportsDialog
import io.nativeforge.app.ui.navigation.NativeForgeNavHost
import io.nativeforge.core.ui.theme.NativeForgeTheme

class MainActivity : ComponentActivity() {
    /** Set when the remote access notification was tapped; the navigation host opens that screen. */
    private val openRemote = androidx.compose.runtime.mutableStateOf(false)

    /** Key of a project to open, set when a home screen widget asked for the IDE (see [openProjectExtras]). */
    private val openProject = androidx.compose.runtime.mutableStateOf<String?>(null)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        openRemote.value = savedInstanceState == null && wantsRemote(intent)
        if (savedInstanceState == null) openProject.value = projectToOpen(intent)
        val settingsRepository = (application as NativeForgeApplication).container.settings
        applySystemBars(settingsRepository.settings.value.appTheme.palette.isDark)
        setContent {
            val settings by settingsRepository.settings.collectAsStateWithLifecycle()
            val dark = settings.appTheme.palette.isDark
            LaunchedEffect(dark) { applySystemBars(dark) }
            NativeForgeTheme(theme = settings.appTheme) {
                NativeForgeNavHost(
                    openRemote = openRemote.value,
                    onRemoteOpened = { openRemote.value = false },
                    openProject = openProject.value,
                    onProjectOpened = { openProject.value = null },
                )
                // After a crash: the report of what happened, to read and share.
                if (savedInstanceState == null) NewCrashReportsDialog()
            }
        }
    }

    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        if (wantsRemote(intent)) openRemote.value = true
        projectToOpen(intent)?.let { openProject.value = it }
    }

    override fun onStop() {
        super.onStop()
        // Names, looks and projects may have changed while the IDE was open: redraw home screen widgets.
        io.nativeforge.app.widget.ProjectWidgetUpdater.refreshAll(this)
    }

    /**
     * The project a widget's "Open in NativeForge" asked for. This activity is exported, so the
     * request also carries [LINK_TOKEN], a random value that only this process knows: another
     * app cannot make the IDE open a project. The key itself is checked again by the
     * repository when the workspace opens it.
     */
    private fun projectToOpen(intent: android.content.Intent?): String? =
        try {
            intent?.getStringExtra(EXTRA_OPEN_PROJECT)
                ?.takeIf { intent.getStringExtra(EXTRA_LINK_TOKEN) == LINK_TOKEN }
        } catch (e: RuntimeException) {
            null
        }

    /**
     * True when the remote access notification opened the app. This activity is exported (it is
     * the launcher entry), so any app can start it with any extras: one that cannot be
     * unparcelled (a class this app does not have) throws from getBooleanExtra and would crash
     * the IDE. Such an intent simply opens the app.
     */
    private fun wantsRemote(intent: android.content.Intent?): Boolean =
        try {
            intent?.getBooleanExtra(EXTRA_OPEN_REMOTE, false) == true
        } catch (e: RuntimeException) {
            android.util.Log.w("MainActivity", "Ignoring unreadable intent extras", e)
            false
        }

    /** Physical keyboard shortcuts (Ctrl+S, F5...) reach the workspace before the editor view. */
    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        io.nativeforge.app.ui.workspace.commands.KeyboardShortcuts.dispatch(event) || super.dispatchKeyEvent(event)

    /** Ctrl + mouse wheel zooms the editor, as in desktop editors. */
    override fun dispatchGenericMotionEvent(event: MotionEvent): Boolean {
        if (event.action == MotionEvent.ACTION_SCROLL && event.metaState and KeyEvent.META_CTRL_ON != 0) {
            val delta = event.getAxisValue(MotionEvent.AXIS_VSCROLL)
            if (delta != 0f) {
                val settings = (application as NativeForgeApplication).container.settings
                settings.update { s ->
                    s.withEditorFontSize(io.nativeforge.feature.editor.EditorFontSize.step(s.editor.fontSizeSp, if (delta > 0) 1 else -1).toFloat())
                }
                return true
            }
        }
        return super.dispatchGenericMotionEvent(event)
    }

    /** System bar icons follow the app theme, not the phone's light/dark mode. */
    private fun applySystemBars(dark: Boolean) {
        val style = if (dark) SystemBarStyle.dark(Color.TRANSPARENT) else SystemBarStyle.light(Color.TRANSPARENT, Color.TRANSPARENT)
        enableEdgeToEdge(statusBarStyle = style, navigationBarStyle = style)
    }

    companion object {
        const val EXTRA_OPEN_REMOTE = "io.nativeforge.app.OPEN_REMOTE"
        private const val EXTRA_OPEN_PROJECT = "io.nativeforge.app.OPEN_PROJECT"
        private const val EXTRA_LINK_TOKEN = "io.nativeforge.app.LINK_TOKEN"

        /** Changes each time the process starts; see [projectToOpen]. */
        private val LINK_TOKEN: String = java.util.UUID.randomUUID().toString()

        /** Makes [intent] open the project with [key] in the workspace, from inside this app. */
        fun openProjectExtras(intent: android.content.Intent, key: String): android.content.Intent =
            intent.putExtra(EXTRA_OPEN_PROJECT, key).putExtra(EXTRA_LINK_TOKEN, LINK_TOKEN)
    }
}
