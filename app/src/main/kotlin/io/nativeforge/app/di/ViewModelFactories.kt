package io.nativeforge.app.di

import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalContext
import io.nativeforge.app.NativeForgeApplication
import io.nativeforge.app.ui.export.ExportRuntime
import io.nativeforge.app.ui.export.ExportViewModel
import io.nativeforge.app.ui.home.HomeViewModel
import io.nativeforge.app.ui.packages.PackagesViewModel
import io.nativeforge.app.ui.settings.TabWidthViewModel

/** Access to the [AppContainer] from composables. */
@Composable
fun appContainer(): AppContainer =
    (LocalContext.current.applicationContext as NativeForgeApplication).container

// View models get only the parts of the container they use, so their dependencies can be read
// from the constructor and replaced in a test. They are built here, where the container is.

fun AppContainer.homeViewModel() = HomeViewModel(
    repository = projectRepository,
    packageManager = packageManager,
    projectPackages = projectPackages,
    toolchain = toolchain,
    layout = layout,
    git = { git },
    exportsDirectory = { exportsDirectory },
    strings = strings,
    dispatchers = dispatchers,
)

fun AppContainer.packagesViewModel() = PackagesViewModel(packageManager, strings)

fun AppContainer.tabWidthViewModel() = TabWidthViewModel(settings, projectRepository, strings, dispatchers)

fun AppContainer.exportViewModel(projectName: String) = ExportViewModel(
    projectName = projectName,
    projects = projectRepository,
    keys = signingKeys,
    defaultKey = signingKeyStore,
    appExport = exportApp,
    webExport = exportWeb,
    copyleftPackages = { exportLicenses.copyleftPackages(it) },
    runtime = ExportRuntime(
        abi = abi,
        templateApk = ::runtimeTemplateApk,
        bundleSkeleton = ::runtimeBundleSkeleton,
        outputDirectory = { exportsDirectory },
    ),
    strings = strings,
    logger = logger,
    dispatchers = dispatchers,
)
