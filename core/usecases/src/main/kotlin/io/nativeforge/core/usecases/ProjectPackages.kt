package io.nativeforge.core.usecases

import io.nativeforge.core.packages.PackageManager
import io.nativeforge.core.packages.install.PackageLicense
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.toolchain.NativeDependency
import kotlinx.coroutines.flow.Flow

/**
 * What the use cases need from the package manager, and nothing more. The use cases depend on
 * this small interface instead of [PackageManager] itself, so their tests use a fake and never
 * download or unpack anything.
 */
interface ProjectPackages {
    /** Reinstalls bundled libraries whose archive changed since they were installed; their names. */
    suspend fun updateBundled(): List<String>

    fun isInstalled(name: String): Boolean

    /** Installs [names] and their dependencies (see [PackageManager.install]). */
    fun install(names: List<String>): Flow<InstallEvent>

    /** Build inputs of the installed packages among [names] (see [PackageManager.nativeDependencies]). */
    fun nativeDependencies(names: List<String>): List<NativeDependency>

    /** License files of the installed packages among [names] (see [PackageManager.licenses]). */
    fun licenses(names: List<String>): List<PackageLicense>

    /** Download size of [name] when the package lists know it. */
    fun downloadSize(name: String): Long?
}

/** [ProjectPackages] backed by the app's [PackageManager]; [bundledSourceId] is the index shipped in the APK. */
class ManagedProjectPackages(
    private val manager: PackageManager,
    private val bundledSourceId: String,
) : ProjectPackages {
    override suspend fun updateBundled(): List<String> = manager.updateOutdated(bundledSourceId)

    override fun isInstalled(name: String): Boolean = manager.isInstalled(name)

    override fun install(names: List<String>): Flow<InstallEvent> = manager.install(names)

    override fun nativeDependencies(names: List<String>): List<NativeDependency> = manager.nativeDependencies(names)

    override fun licenses(names: List<String>): List<PackageLicense> = manager.licenses(names)

    override fun downloadSize(name: String): Long? = manager.catalog.value.firstOrNull { it.name == name }?.sizeBytes
}
