package io.nativeforge.app.widget

import android.appwidget.AppWidgetManager
import android.content.Intent
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.width
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.lifecycleScope
import io.nativeforge.app.MainActivity
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.R
import io.nativeforge.app.run.ProgramRunner
import io.nativeforge.app.ui.home.ProjectBadge
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.project.ProjectTrust
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.widget.WidgetTarget
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.theme.NativeForgeTheme
import io.nativeforge.core.usecases.ProjectBuildEvent
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.util.concurrent.atomic.AtomicBoolean

/**
 * What a tap on a project widget opens: a small card over the home screen that builds the
 * project (only what changed, with the same steps as the Run button) and starts the program.
 * When something stands in the way (the project is gone, not trusted yet, the toolchain is not
 * installed, the build failed) it says so and offers to open the IDE.
 *
 * Not exported: only the widget's own PendingIntent starts it, with nothing but a widget id. The
 * project comes from [io.nativeforge.core.project.widget.ProjectWidgets], which opens it through
 * the repository's checks.
 */
class ProjectWidgetLaunchActivity : ComponentActivity() {
    private val container get() = (application as NativeForgeApplication).container
    private val state = MutableStateFlow<LaunchState>(LaunchState.Loading)
    private var job: Job? = null
    private var ownsRun = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val widgetId = intent.getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, AppWidgetManager.INVALID_APPWIDGET_ID)
        // One widget run at a time: a second tap while building would build the same folder twice.
        if (!running.compareAndSet(false, true)) {
            android.widget.Toast.makeText(this, R.string.widget_already_running, android.widget.Toast.LENGTH_SHORT).show()
            finish()
            return
        }
        ownsRun = true
        setContent {
            val settings by container.settings.settings.collectAsStateWithLifecycle()
            NativeForgeTheme(theme = settings.appTheme) {
                val current by state.collectAsStateWithLifecycle()
                BackHandler { cancelAndClose() }
                LaunchCard(
                    state = current,
                    onCancel = ::cancelAndClose,
                    onOpenIde = ::openIde,
                    onChooseProject = { chooseProject(widgetId) },
                )
            }
        }
        job = lifecycleScope.launch { start(widgetId) }
    }

    override fun onDestroy() {
        if (ownsRun) running.set(false)
        super.onDestroy()
    }

    private suspend fun start(widgetId: Int) {
        val project = when (val target = container.projectWidgets.target(widgetId)) {
            WidgetTarget.Unbound -> return chooseProject(widgetId)
            is WidgetTarget.Missing -> return state.emit(LaunchState.Missing)
            is WidgetTarget.Ready -> target.project
        }
        if (!container.projectTrust.isTrusted(project.root)) {
            return state.emit(LaunchState.Blocked(project, ProjectTrust.UNTRUSTED_MESSAGE))
        }
        val missing = withContext(container.dispatchers.io) { container.toolchain.missingComponents() }
        if (missing.isNotEmpty()) {
            return state.emit(LaunchState.Blocked(project, getString(R.string.widget_toolchain_missing)))
        }
        state.emit(LaunchState.Building(project, getString(R.string.widget_building)))
        val artifact = build(project) ?: return state.emit(LaunchState.Blocked(project, getString(R.string.widget_build_failed)))
        // Started only while this card is on screen: Android does not let a background app open
        // a program. Built anyway, so the next tap starts it at once.
        if (!lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) return finish()
        val error = ProgramRunner.run(this, container, project, artifact)
        if (error == null) finish() else state.emit(LaunchState.Blocked(project, error))
    }

    /** Builds like the Run button; the program to run, or null when a step failed. */
    private suspend fun build(project: Project): BuildArtifact? {
        var artifact: BuildArtifact? = null
        var failed = false
        container.buildProject.build(project).collect { event ->
            when (event) {
                is ProjectBuildEvent.InstallingPackages ->
                    state.emit(LaunchState.Building(project, getString(R.string.widget_installing, event.names.joinToString())))
                is ProjectBuildEvent.PackagesFailed -> failed = true
                is ProjectBuildEvent.Build -> when (val build = event.event) {
                    is BuildEvent.StepLaunched -> state.emit(LaunchState.Building(project, build.step.description))
                    is BuildEvent.StepStarted -> state.emit(LaunchState.Building(project, build.step.description))
                    is BuildEvent.Finished -> if (build.result.success) artifact = build.result.artifact else failed = true
                    else -> Unit
                }
                else -> Unit
            }
        }
        return if (failed) null else artifact
    }

    private fun cancelAndClose() {
        job?.cancel()
        finish()
    }

    /** Opens the project in the IDE (or the IDE's home when there is no project to open). */
    private fun openIde() {
        val project = (state.value as? LaunchState.Blocked)?.project
        val intent = Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        if (project != null) MainActivity.openProjectExtras(intent, project.key)
        startActivity(intent)
        finish()
    }

    private fun chooseProject(widgetId: Int) {
        startActivity(
            Intent(this, ProjectWidgetConfigureActivity::class.java)
                .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, widgetId)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
        )
        finish()
    }

    private companion object {
        val running = AtomicBoolean(false)
    }
}

private sealed interface LaunchState {
    data object Loading : LaunchState
    data object Missing : LaunchState
    data class Building(val project: Project, val step: String) : LaunchState
    data class Blocked(val project: Project, val message: String) : LaunchState
}

@Composable
private fun LaunchCard(state: LaunchState, onCancel: () -> Unit, onOpenIde: () -> Unit, onChooseProject: () -> Unit) {
    Box(Modifier.fillMaxSize().padding(24.dp), contentAlignment = Alignment.Center) {
        Surface(
            shape = MaterialTheme.shapes.medium,
            color = MaterialTheme.colorScheme.surfaceContainerLow,
            tonalElevation = 6.dp,
            shadowElevation = 8.dp,
            modifier = Modifier.widthIn(max = 420.dp).fillMaxWidth(),
        ) {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                val project = (state as? LaunchState.Building)?.project ?: (state as? LaunchState.Blocked)?.project
                Row(verticalAlignment = Alignment.CenterVertically) {
                    if (project != null) {
                        ProjectBadge(project.config.appearance, project.config.runtime, project.name)
                        Spacer(Modifier.width(12.dp))
                    }
                    Text(
                        project?.name ?: stringResource(if (state is LaunchState.Missing) R.string.widget_missing_title else R.string.app_name),
                        style = MaterialTheme.typography.titleSmall,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                when (state) {
                    LaunchState.Loading -> LinearProgressIndicator(Modifier.fillMaxWidth())
                    is LaunchState.Building -> {
                        Text(state.step, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 2, overflow = TextOverflow.Ellipsis)
                        LinearProgressIndicator(Modifier.fillMaxWidth())
                    }
                    LaunchState.Missing -> Text(stringResource(R.string.widget_missing_message), style = MaterialTheme.typography.bodyMedium)
                    is LaunchState.Blocked -> Text(state.message, style = MaterialTheme.typography.bodyMedium)
                }
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) {
                    when (state) {
                        LaunchState.Loading, is LaunchState.Building -> DialogSecondaryButton(stringResource(R.string.action_cancel), onCancel)
                        LaunchState.Missing -> {
                            DialogSecondaryButton(stringResource(R.string.action_close), onCancel)
                            DialogPrimaryButton(stringResource(R.string.widget_choose_project), onChooseProject)
                        }
                        is LaunchState.Blocked -> {
                            DialogSecondaryButton(stringResource(R.string.action_close), onCancel)
                            DialogPrimaryButton(stringResource(R.string.widget_open_in_ide), onOpenIde)
                        }
                    }
                }
            }
        }
    }
}
