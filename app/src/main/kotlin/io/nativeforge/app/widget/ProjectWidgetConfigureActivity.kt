package io.nativeforge.app.widget

import android.app.Activity
import android.appwidget.AppWidgetManager
import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.FolderOff
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.lifecycleScope
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.R
import io.nativeforge.app.ui.applySystemBars
import io.nativeforge.app.ui.home.ProjectBadge
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.EmptyState
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.NativeForgeTheme
import kotlinx.coroutines.launch

/**
 * Picks the project a home screen widget runs: shown by the launcher when the widget is placed
 * (and when it is reconfigured), and by a widget whose project is missing.
 *
 * Exported because launchers start it. Any app could start it too, so it only accepts a widget
 * id that belongs to this app's provider, and it only binds what the user taps in the list of
 * their own projects; it returns nothing but that id.
 */
class ProjectWidgetConfigureActivity : ComponentActivity() {
    private val container get() = (application as NativeForgeApplication).container

    private var widgetId = AppWidgetManager.INVALID_APPWIDGET_ID

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Leaving without a choice cancels: the launcher then removes a widget it just placed.
        setResult(Activity.RESULT_CANCELED)
        widgetId = readWidgetId(intent)
        if (!ProjectWidgetUpdater.isOurWidget(this, widgetId)) {
            finish()
            return
        }
        applySystemBars(container.settings.settings.value.appTheme.palette.isDark)
        setContent {
            val settings by container.settings.settings.collectAsStateWithLifecycle()
            NativeForgeTheme(theme = settings.appTheme) {
                var projects by remember { mutableStateOf<List<Project>?>(null) }
                androidx.compose.runtime.LaunchedEffect(Unit) { projects = container.projectRepository.listProjects() }
                ProjectPicker(projects, onPick = ::choose, onBack = ::finish)
            }
        }
    }

    private fun choose(project: Project) {
        lifecycleScope.launch {
            if (!container.projectWidgets.bind(widgetId, project)) {
                android.widget.Toast.makeText(this@ProjectWidgetConfigureActivity, R.string.widget_project_unavailable, android.widget.Toast.LENGTH_LONG).show()
                return@launch
            }
            ProjectWidgetUpdater.update(this@ProjectWidgetConfigureActivity, intArrayOf(widgetId))
            setResult(Activity.RESULT_OK, Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, widgetId))
            finish()
        }
    }

    /** Extras another app sent may not unparcel; such an intent is simply refused. */
    private fun readWidgetId(intent: Intent?): Int =
        try {
            intent?.getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, AppWidgetManager.INVALID_APPWIDGET_ID)
                ?: AppWidgetManager.INVALID_APPWIDGET_ID
        } catch (e: RuntimeException) {
            AppWidgetManager.INVALID_APPWIDGET_ID
        }
}

@Composable
private fun ProjectPicker(projects: List<Project>?, onPick: (Project) -> Unit, onBack: () -> Unit) {
    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surface)) {
        CompactTopBar(
            title = stringResource(R.string.widget_pick_title),
            subtitle = stringResource(R.string.widget_pick_subtitle),
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
        )
        when {
            projects == null -> Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
            projects.isEmpty() -> EmptyState(
                icon = Icons.Filled.FolderOff,
                title = stringResource(R.string.widget_pick_empty_title),
                message = stringResource(R.string.widget_pick_empty_message),
            )
            else -> LazyColumn(Modifier.fillMaxSize().navigationBarsPadding()) {
                items(projects, key = { it.key }) { project -> ProjectRow(project, onClick = { onPick(project) }) }
            }
        }
    }
}

@Composable
private fun ProjectRow(project: Project, onClick: () -> Unit) {
    val config = project.config
    Row(
        Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        ProjectBadge(config.appearance, config.runtime, project.name)
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(project.name, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(
                if (project.isExternal) project.root.path.removePrefix("/storage/emulated/0/") else stringResource(R.string.widget_pick_internal),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1,
                overflow = TextOverflow.StartEllipsis,
            )
        }
    }
}
