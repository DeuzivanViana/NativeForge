package io.nativeforge.app.ui.progress

import android.os.SystemClock
import android.text.format.DateUtils
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.width
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import io.nativeforge.core.ui.component.ProgressBar
import kotlinx.coroutines.delay

/**
 * What a long action is doing now. [detail] is for programmers: the step the compiler is at,
 * the package and its version, bytes and speed.
 *
 * @param progress 0..1, or null when it cannot be told.
 * @param startedAt when the whole action began ([SystemClock.elapsedRealtime]), or null to show no time.
 */
data class TaskStatus(
    val title: String,
    val detail: String? = null,
    val progress: Float? = null,
    val startedAt: Long? = null,
)

/** [status] with the time it has been running, its technical [TaskStatus.detail] and a bar. */
@Composable
fun TaskStatusView(status: TaskStatus, modifier: Modifier = Modifier) {
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                status.title,
                style = MaterialTheme.typography.bodySmall,
                maxLines = 2,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            status.startedAt?.let {
                Spacer(Modifier.width(8.dp))
                ElapsedTime(it)
            }
        }
        ProgressBar(status.progress, Modifier.fillMaxWidth())
        status.detail?.let {
            Text(
                it,
                style = MaterialTheme.typography.labelSmall,
                fontFamily = FontFamily.Monospace,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 3,
                overflow = TextOverflow.Ellipsis,
            )
        }
    }
}

/** "0:42", counting: it shows that the app is alive during a step that reports nothing. */
@Composable
private fun ElapsedTime(startedAt: Long) {
    var now by remember(startedAt) { mutableLongStateOf(SystemClock.elapsedRealtime()) }
    LaunchedEffect(startedAt) {
        while (true) {
            // Wakes when the shown second changes, not a drifting second later.
            delay(1_000 - (SystemClock.elapsedRealtime() - startedAt).mod(1_000L))
            now = SystemClock.elapsedRealtime()
        }
    }
    Text(
        DateUtils.formatElapsedTime((now - startedAt).coerceAtLeast(0) / 1_000),
        style = MaterialTheme.typography.labelSmall,
        fontFamily = FontFamily.Monospace,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}
