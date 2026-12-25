package io.nativeforge.app.ui.packages

import android.os.SystemClock
import androidx.annotation.StringRes
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import io.nativeforge.app.R
import io.nativeforge.app.i18n.AppStrings
import io.nativeforge.app.ui.progress.InstallNarrator
import io.nativeforge.app.ui.progress.TaskStatus
import io.nativeforge.core.packages.PackageManager
import io.nativeforge.core.common.Outcome
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.PackageInfo
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

data class PackageRow(val info: PackageInfo, val installed: Boolean) {
    /** Libraries built for Android graphics (SDL3, raylib, SFML...), as opposed to Termux console packages. */
    val isAndroidLibrary: Boolean get() = info.sourceId.startsWith("nativeforge")
}

enum class PackageFilter(@StringRes val label: Int) {
    ALL(R.string.packages_filter_all),
    ANDROID(R.string.packages_filter_android),
    TERMUX(R.string.packages_filter_termux),
    INSTALLED(R.string.packages_filter_installed),
}

data class PackagesUiState(
    val query: String = "",
    val filter: PackageFilter = PackageFilter.ALL,
    val rows: List<PackageRow> = emptyList(),
    val loading: Boolean = false,
    val busyPackage: String? = null,
    /** How the last action ended. */
    val status: String? = null,
    /** The install or removal in progress. */
    val task: TaskStatus? = null,
)

/** The Packages screen: browse, install and remove packages. */
class PackagesViewModel(private val manager: PackageManager, private val strings: AppStrings) : ViewModel() {
    private val ui = MutableStateFlow(PackagesUiState())

    val state: StateFlow<PackagesUiState> = combine(ui, manager.catalog, manager.installed) { uiState, catalog, installed ->
        val installedNames = installed.map { it.info.name }.toSet()
        val query = uiState.query.trim().lowercase()
        val rows = catalog
            .map { PackageRow(it, it.name in installedNames) }
            .filter { query.isEmpty() || query in it.info.name.lowercase() || query in it.info.description.lowercase() }
            .filter { row ->
                when (uiState.filter) {
                    PackageFilter.ALL -> true
                    PackageFilter.ANDROID -> row.isAndroidLibrary
                    PackageFilter.TERMUX -> !row.isAndroidLibrary
                    PackageFilter.INSTALLED -> row.installed
                }
            }
            // Installed first, then the bundled Android graphics libraries, then by name.
            .sortedWith(compareBy({ !it.installed }, { !it.isAndroidLibrary }, { it.info.name }))
            .take(MAX_ROWS)
        uiState.copy(rows = rows)
    }.stateIn(viewModelScope, SharingStarted.WhileSubscribed(5_000), PackagesUiState())

    init {
        viewModelScope.launch { manager.loadInstalled() }
        if (!manager.allSourcesLoaded) refresh()
    }

    fun setQuery(query: String) = ui.update { it.copy(query = query) }

    fun setFilter(filter: PackageFilter) = ui.update { it.copy(filter = filter) }

    fun refresh() {
        viewModelScope.launch {
            ui.update { it.copy(loading = true) }
            val result = manager.refresh()
            ui.update { it.copy(loading = false, status = (result as? Outcome.Failure)?.error?.message) }
        }
    }

    fun install(name: String) {
        viewModelScope.launch {
            val startedAt = SystemClock.elapsedRealtime()
            val narrator = InstallNarrator(strings, startedAt)
            ui.update { it.copy(busyPackage = name, status = null, task = TaskStatus(strings.get(R.string.packages_installing, name), startedAt = startedAt)) }
            manager.install(listOf(name)).collect { event ->
                when (event) {
                    is InstallEvent.Failed -> ui.update { it.copy(status = event.error.message) }
                    InstallEvent.Completed -> ui.update { it.copy(status = strings.get(R.string.packages_installed, name)) }
                    else -> narrator.after(event)?.let { task -> ui.update { it.copy(task = task) } }
                }
            }
            ui.update { it.copy(busyPackage = null, task = null) }
        }
    }

    fun uninstall(name: String) {
        viewModelScope.launch {
            val task = TaskStatus(strings.get(R.string.progress_removing_package, name), startedAt = SystemClock.elapsedRealtime())
            ui.update { it.copy(busyPackage = name, status = null, task = task) }
            val result = manager.uninstall(name)
            ui.update { it.copy(busyPackage = null, task = null, status = (result as? Outcome.Failure)?.error?.message ?: strings.get(R.string.packages_removed, name)) }
        }
    }

    private companion object {
        const val MAX_ROWS = 300
    }
}
