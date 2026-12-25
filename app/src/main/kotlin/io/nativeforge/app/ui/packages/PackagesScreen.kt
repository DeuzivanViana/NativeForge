package io.nativeforge.app.ui.packages

import androidx.compose.foundation.background
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Search
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import androidx.lifecycle.viewmodel.initializer
import androidx.lifecycle.viewmodel.viewModelFactory
import io.nativeforge.app.R
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.di.packagesViewModel
import io.nativeforge.app.ui.progress.TaskStatusView
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.NfConfirmDialog
import io.nativeforge.core.ui.component.centringPadding
import io.nativeforge.core.ui.component.Tag
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.theme.LocalDiagnosticColors

@Composable
fun PackagesScreen(onBack: () -> Unit) {
    val container = appContainer()
    val viewModel: PackagesViewModel = viewModel(factory = viewModelFactory { initializer { container.packagesViewModel() } })
    val state by viewModel.state.collectAsStateWithLifecycle()
    // Package waiting for the user to confirm its removal, so a stray tap on Remove does nothing.
    var pendingRemoval by rememberSaveable { mutableStateOf<String?>(null) }

    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)) {
        CompactTopBar(
            title = stringResource(R.string.common_packages),
            subtitle = stringResource(R.string.packages_subtitle),
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
            actions = { ToolbarIconButton(Icons.Filled.Refresh, stringResource(R.string.explorer_refresh), viewModel::refresh) },
        )
        // On a tablet the list stays at most 840dp wide and centred; the side room is padding, so
        // the whole screen still scrolls.
        BoxWithConstraints(Modifier.fillMaxWidth().weight(1f)) {
            val side = centringPadding(maxWidth, PackagesMaxWidth, 0.dp)
            Column(Modifier.fillMaxSize()) {
                SearchField(state.query, viewModel::setQuery, Modifier.padding(horizontal = side))
                Row(
                    Modifier.fillMaxWidth().padding(horizontal = side).horizontalScroll(rememberScrollState()).padding(horizontal = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    PackageFilter.entries.forEach { filter ->
                        FilterChip(
                            selected = state.filter == filter,
                            onClick = { viewModel.setFilter(filter) },
                            label = { Text(stringResource(filter.label), style = MaterialTheme.typography.labelMedium) },
                            modifier = Modifier.height(28.dp),
                        )
                    }
                }
                if (state.loading) LinearProgressIndicator(Modifier.fillMaxWidth())
                state.task?.let { TaskStatusView(it, Modifier.padding(horizontal = side).padding(horizontal = 12.dp, vertical = 6.dp)) }
                state.status?.let {
                    Text(
                        it,
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.padding(horizontal = side).padding(horizontal = 12.dp, vertical = 2.dp),
                    )
                }
                HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
                LazyColumn(Modifier.fillMaxSize().navigationBarsPadding(), contentPadding = PaddingValues(horizontal = side)) {
                    items(state.rows, key = { it.info.name }) { row ->
                        Row(
                            Modifier.fillMaxWidth().heightIn(min = 48.dp).padding(horizontal = 12.dp, vertical = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Column(Modifier.weight(1f)) {
                                Row(verticalAlignment = Alignment.CenterVertically) {
                                    // Long names shrink with an ellipsis; version and tags never wrap.
                                    Text(
                                        row.info.name,
                                        style = MaterialTheme.typography.bodyMedium,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                        modifier = Modifier.weight(1f, fill = false),
                                    )
                                    Spacer(Modifier.width(6.dp))
                                    Text(
                                        row.info.version,
                                        style = MaterialTheme.typography.labelSmall,
                                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                                        maxLines = 1,
                                        softWrap = false,
                                        overflow = TextOverflow.Ellipsis,
                                        modifier = Modifier.widthIn(max = 96.dp),
                                    )
                                    if (row.isAndroidLibrary) {
                                        Spacer(Modifier.width(6.dp))
                                        Tag("Android")
                                    }
                                    if (row.installed) {
                                        Spacer(Modifier.width(6.dp))
                                        Tag(stringResource(R.string.packages_filter_installed), color = LocalDiagnosticColors.current.success)
                                    }
                                }
                                Text(
                                    row.info.description,
                                    style = MaterialTheme.typography.labelSmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                    maxLines = 2,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                            when {
                                state.busyPackage == row.info.name -> CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                                row.installed -> TextButton(onClick = { pendingRemoval = row.info.name }, enabled = state.busyPackage == null) {
                                    Text(stringResource(R.string.action_remove), color = MaterialTheme.colorScheme.error, maxLines = 1, softWrap = false)
                                }
                                else -> TextButton(onClick = { viewModel.install(row.info.name) }, enabled = state.busyPackage == null) {
                                    Text(stringResource(R.string.action_install), maxLines = 1, softWrap = false)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    pendingRemoval?.let { name ->
        NfConfirmDialog(
            title = stringResource(R.string.packages_remove_title, name),
            message = stringResource(R.string.packages_remove_message),
            confirmLabel = stringResource(R.string.action_remove),
            destructive = true,
            onConfirm = { viewModel.uninstall(name); pendingRemoval = null },
            onDismiss = { pendingRemoval = null },
        )
    }
}

/** Widest the packages list gets on a tablet. */
private val PackagesMaxWidth = 840.dp

@Composable
private fun SearchField(query: String, onChange: (String) -> Unit, modifier: Modifier = Modifier) {
    val colors = MaterialTheme.colorScheme
    Surface(
        color = colors.surfaceContainerHigh,
        shape = MaterialTheme.shapes.small,
        modifier = modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 6.dp).height(34.dp),
    ) {
        Row(Modifier.padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            Icon(Icons.Filled.Search, contentDescription = null, modifier = Modifier.size(16.dp), tint = colors.onSurfaceVariant)
            Spacer(Modifier.width(6.dp))
            Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
                if (query.isEmpty()) {
                    Text(stringResource(R.string.packages_search_placeholder), style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
                }
                BasicTextField(
                    value = query,
                    onValueChange = onChange,
                    singleLine = true,
                    textStyle = MaterialTheme.typography.bodySmall.copy(color = colors.onSurface),
                    cursorBrush = SolidColor(colors.primary),
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }
    }
}
