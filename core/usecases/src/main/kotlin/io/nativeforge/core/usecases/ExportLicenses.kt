package io.nativeforge.core.usecases

import io.nativeforge.core.export.license.ExportKind
import io.nativeforge.core.export.license.LicenseCatalog
import io.nativeforge.core.export.license.LicenseNotice
import io.nativeforge.core.export.license.LicenseNotices
import io.nativeforge.core.export.license.LicenseText
import io.nativeforge.core.project.model.Project

/**
 * The licenses of what an export contains: NativeForge's runtime files and the project's
 * libraries. Bundled libraries come from the app's list ([catalog]), packages from Termux or
 * the user's repositories from the license files they install.
 */
class ExportLicenses(private val catalog: () -> LicenseCatalog, private val packages: ProjectPackages) {

    /** The notices of [project]'s exported app, called [appName]. Its packages are installed by then. */
    fun forApp(project: Project, appName: String): String =
        write(ExportKind.APP, packages.nativeDependencies(project.config.packages).map { it.name }, appName)

    /**
     * The notices of an app that is built elsewhere from an Android Studio project with the
     * bundled libraries [packageNames], which need not be installed.
     */
    fun forStudio(packageNames: List<String>, appName: String): String = write(ExportKind.APP, packageNames, appName)

    /** The notices of a web page whose program was built with [packageNames]. */
    fun forWeb(packageNames: List<String>, title: String): String = write(ExportKind.WEB, packageNames, title)

    /**
     * Packages of [project] whose license can set terms for the whole app (GPL, LGPL, Slint).
     * One that is not installed yet is only known when it is a bundled library.
     */
    fun copyleftPackages(project: Project): List<String> {
        val list = catalog()
        val (bundled, others) = project.config.packages.partition { list.library(it) != null }
        return bundled.filter { list.library(it)?.copyleft == true } + packages.licenses(others).filter { it.isCopyleft }.map { it.name }
    }

    private fun write(kind: ExportKind, names: List<String>, program: String): String {
        val list = catalog()
        val libraries = names.distinct().flatMap { name ->
            list.library(name)?.let { listOf(list.notice(it)) }
                ?: packages.licenses(listOf(name)).map { license ->
                    LicenseNotice(
                        name = license.name,
                        version = license.version,
                        license = license.names.joinToString().ifEmpty { null },
                        url = null,
                        texts = license.texts.map { (file, text) -> LicenseText(file, text) },
                    )
                }
        }
        return LicenseNotices.write(program, libraries + list.runtimeNotices(kind))
    }
}
