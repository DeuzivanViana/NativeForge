package io.nativeforge.app.ui.navigation

import android.net.Uri
import androidx.compose.runtime.Composable
import androidx.lifecycle.Lifecycle
import androidx.navigation.NavBackStackEntry
import androidx.navigation.NavType
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.rememberNavController
import androidx.navigation.navArgument
import io.nativeforge.app.ui.export.ExportScreen
import io.nativeforge.app.ui.home.HomeScreen
import io.nativeforge.app.ui.legal.AppLicenseScreen
import io.nativeforge.app.ui.legal.ComponentLicenseScreen
import io.nativeforge.app.ui.legal.LicensesScreen
import io.nativeforge.app.ui.legal.PrivacyScreen
import io.nativeforge.app.ui.packages.PackagesScreen
import io.nativeforge.app.ui.settings.SettingsScreen
import io.nativeforge.app.ui.workspace.WorkspaceScreen

/** Navigation routes. Add a screen by adding a route here and a `composable` entry below. */
object Routes {
    const val HOME = "home"
    const val PACKAGES = "packages"
    const val SETTINGS = "settings"
    const val WORKSPACE = "workspace/{project}"
    const val EXPORT = "export/{project}"
    const val REMOTE = "remote"
    const val LICENSES = "licenses"
    const val APP_LICENSE = "licenses/nativeforge"
    const val COMPONENT_LICENSE = "licenses/component/{name}"
    const val PRIVACY = "privacy"

    fun workspace(project: String) = "workspace/${Uri.encode(project)}"
    fun export(project: String) = "export/${Uri.encode(project)}"
    fun componentLicense(name: String) = "licenses/component/${Uri.encode(name)}"
}

@Composable
fun NativeForgeNavHost(
    openRemote: Boolean = false,
    onRemoteOpened: () -> Unit = {},
    openProject: String? = null,
    onProjectOpened: () -> Unit = {},
) {
    val navController = rememberNavController()
    androidx.compose.runtime.LaunchedEffect(openRemote) {
        if (openRemote) {
            navController.navigate(Routes.REMOTE) { launchSingleTop = true }
            onRemoteOpened()
        }
    }
    // From a home screen widget: the project on top of the home screen, whatever was open before.
    androidx.compose.runtime.LaunchedEffect(openProject) {
        if (openProject != null) {
            navController.navigate(Routes.workspace(openProject)) { popUpTo(Routes.HOME) }
            onProjectOpened()
        }
    }
    val projectArgument = listOf(navArgument("project") { type = NavType.StringType })

    NavHost(navController = navController, startDestination = Routes.HOME) {
        composable(Routes.HOME) { entry ->
            HomeScreen(
                onOpenProject = { entry.ifResumed { navController.navigate(Routes.workspace(it)) } },
                onOpenPackages = { entry.ifResumed { navController.navigate(Routes.PACKAGES) } },
                onOpenSettings = { entry.ifResumed { navController.navigate(Routes.SETTINGS) } },
                onOpenRemote = { entry.ifResumed { navController.navigate(Routes.REMOTE) } },
            )
        }
        composable(Routes.REMOTE) { entry ->
            io.nativeforge.app.ui.remote.RemoteAccessScreen(onBack = { entry.ifResumed { navController.popBackStack() } })
        }
        composable(Routes.PACKAGES) { entry ->
            PackagesScreen(onBack = { entry.ifResumed { navController.popBackStack() } })
        }
        composable(Routes.SETTINGS) { entry ->
            SettingsScreen(
                onBack = { entry.ifResumed { navController.popBackStack() } },
                onOpenLicenses = { entry.ifResumed { navController.navigate(Routes.LICENSES) } },
                onOpenPrivacy = { entry.ifResumed { navController.navigate(Routes.PRIVACY) } },
            )
        }
        composable(Routes.LICENSES) { entry ->
            LicensesScreen(
                onBack = { entry.ifResumed { navController.popBackStack() } },
                onOpenAppLicense = { entry.ifResumed { navController.navigate(Routes.APP_LICENSE) } },
                onOpenComponent = { entry.ifResumed { navController.navigate(Routes.componentLicense(it)) } },
            )
        }
        composable(Routes.APP_LICENSE) { entry ->
            AppLicenseScreen(onBack = { entry.ifResumed { navController.popBackStack() } })
        }
        composable(Routes.COMPONENT_LICENSE, arguments = listOf(navArgument("name") { type = NavType.StringType })) { entry ->
            ComponentLicenseScreen(
                name = entry.arguments?.getString("name").orEmpty(),
                onBack = { entry.ifResumed { navController.popBackStack() } },
            )
        }
        composable(Routes.PRIVACY) { entry ->
            PrivacyScreen(onBack = { entry.ifResumed { navController.popBackStack() } })
        }
        composable(Routes.WORKSPACE, arguments = projectArgument) { entry ->
            val project = entry.arguments?.getString("project").orEmpty()
            WorkspaceScreen(
                projectName = project,
                onBack = { entry.ifResumed { navController.popBackStack() } },
                onOpenPackages = { entry.ifResumed { navController.navigate(Routes.PACKAGES) } },
                onExport = { entry.ifResumed { navController.navigate(Routes.export(project)) } },
                onOpenSettings = { entry.ifResumed { navController.navigate(Routes.SETTINGS) } },
            )
        }
        composable(Routes.EXPORT, arguments = projectArgument) { entry ->
            ExportScreen(
                projectName = entry.arguments?.getString("project").orEmpty(),
                onBack = { entry.ifResumed { navController.popBackStack() } },
            )
        }
    }
}

/**
 * Runs [action] only while this screen is the one on top. A quick second tap lands while the
 * first navigation is still animating: a second "back" would pop the home screen too and leave
 * a blank window, a second "open" would stack the same screen twice.
 */
private inline fun NavBackStackEntry.ifResumed(action: () -> Unit) {
    if (lifecycle.currentState == Lifecycle.State.RESUMED) action()
}
