package io.nativeforge.app.testing

import io.nativeforge.core.packages.install.PackageLicense
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.usecases.ProjectPackages
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emptyFlow

/** Every package is installed and up to date. */
object FakeProjectPackages : ProjectPackages {
    override suspend fun updateBundled() = emptyList<String>()
    override fun isInstalled(name: String) = true
    override fun install(names: List<String>): Flow<InstallEvent> = emptyFlow()
    override fun nativeDependencies(names: List<String>) = emptyList<NativeDependency>()
    override fun licenses(names: List<String>) = emptyList<PackageLicense>()
    override fun downloadSize(name: String): Long? = null
}
