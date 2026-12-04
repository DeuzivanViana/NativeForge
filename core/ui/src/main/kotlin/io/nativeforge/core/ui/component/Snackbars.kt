package io.nativeforge.core.ui.component

import androidx.compose.foundation.border
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Snackbar
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import io.nativeforge.core.ui.theme.LocalAppPalette

/**
 * Short in-app messages ("Copied", "Project deleted"), drawn in the app theme. System
 * toasts follow the phone's light or dark mode instead, so they don't match a dark theme.
 */
@Composable
fun NfSnackbarHost(state: SnackbarHostState, modifier: Modifier = Modifier) {
    val palette = LocalAppPalette.current
    SnackbarHost(state, modifier) { data ->
        val shape = MaterialTheme.shapes.medium
        Snackbar(
            snackbarData = data,
            shape = shape,
            containerColor = MaterialTheme.colorScheme.inverseSurface,
            contentColor = MaterialTheme.colorScheme.inverseOnSurface,
            actionColor = MaterialTheme.colorScheme.inversePrimary,
            dismissActionContentColor = MaterialTheme.colorScheme.inverseOnSurface,
            modifier = Modifier
                .padding(horizontal = 12.dp, vertical = 8.dp)
                .then(if (palette.isDark) Modifier.border(1.dp, palette.textMuted.copy(alpha = 0.25f), shape) else Modifier),
        )
    }
}
