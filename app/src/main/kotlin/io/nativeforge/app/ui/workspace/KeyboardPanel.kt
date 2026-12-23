package io.nativeforge.app.ui.workspace

import androidx.activity.compose.LocalActivity
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.isImeVisible
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.LocalView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat

/**
 * Keeps the output panel and the on-screen keyboard from sharing the screen, where they leave
 * only a few lines of code: opening the keyboard closes the panel, and showing the panel (a build
 * started while typing) closes the keyboard. Nothing happens while a dialog is open, because its
 * text fields open the keyboard too, or with a hardware keyboard, which takes no space.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun KeyboardPanelEffect(enabled: Boolean, panelVisible: Boolean, dialogOpen: Boolean, onHidePanel: () -> Unit) {
    val view = LocalView.current
    val window = LocalActivity.current?.window
    KeyboardPanelEffect(
        enabled = enabled,
        keyboardVisible = WindowInsets.isImeVisible,
        panelVisible = panelVisible,
        dialogOpen = dialogOpen,
        onHidePanel = onHidePanel,
        // Compose's keyboard controller ignores the request while a platform view (the editor) has the focus.
        onHideKeyboard = { window?.let { WindowCompat.getInsetsController(it, view).hide(WindowInsetsCompat.Type.ime()) } },
    )
}

@Composable
internal fun KeyboardPanelEffect(
    enabled: Boolean,
    keyboardVisible: Boolean,
    panelVisible: Boolean,
    dialogOpen: Boolean,
    onHidePanel: () -> Unit,
    onHideKeyboard: () -> Unit,
) {
    val active by rememberUpdatedState(enabled && !dialogOpen)
    val hidePanel by rememberUpdatedState(onHidePanel)
    val hideKeyboard by rememberUpdatedState(onHideKeyboard)
    var keyboardWasVisible by remember { mutableStateOf(false) }
    // Only a change of either one counts: closing a dialog must not close the panel behind it.
    LaunchedEffect(keyboardVisible, panelVisible) {
        val keyboardOpened = keyboardVisible && !keyboardWasVisible
        keyboardWasVisible = keyboardVisible
        if (active && keyboardVisible && panelVisible) {
            if (keyboardOpened) hidePanel() else hideKeyboard()
        }
    }
}
