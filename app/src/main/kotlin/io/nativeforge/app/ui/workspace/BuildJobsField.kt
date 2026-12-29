package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import io.nativeforge.app.R
import io.nativeforge.core.toolchain.BuildParallelism
import io.nativeforge.core.ui.component.FieldLabel
import io.nativeforge.core.ui.component.SegmentedChoice
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/**
 * How many files compile at the same time: [jobs], or null for the automatic number, which
 * follows the free memory. A project from a phone with more cores shows this phone's highest
 * number, which is what its builds use, and keeps its own until another one is picked.
 */
@Composable
internal fun BuildJobsField(
    jobs: Int?,
    onJobs: (Int?) -> Unit,
    cores: Int = Runtime.getRuntime().availableProcessors(),
) {
    val used = jobs?.coerceAtMost(cores)
    val options = remember(cores, used) { listOf<Int?>(null) + BuildParallelism.choices(cores, used) }
    // Reads the free memory from /proc.
    val automatic by produceState<Int?>(initialValue = null, cores) {
        value = withContext(Dispatchers.IO) { BuildParallelism.jobs(cores) }
    }
    FieldLabel(stringResource(R.string.build_settings_jobs))
    SegmentedChoice(
        options = options,
        selected = used,
        onSelect = onJobs,
        label = { it?.toString() ?: stringResource(R.string.build_settings_jobs_auto) },
        modifier = Modifier.fillMaxWidth(),
    )
    SettingsHint(
        when (used) {
            null -> automatic?.let { stringResource(R.string.build_settings_jobs_auto_now, it) }
                ?: stringResource(R.string.build_settings_jobs_auto_hint)
            1 -> stringResource(R.string.build_settings_jobs_one_hint)
            else -> stringResource(R.string.build_settings_jobs_hint, used)
        },
    )
}
