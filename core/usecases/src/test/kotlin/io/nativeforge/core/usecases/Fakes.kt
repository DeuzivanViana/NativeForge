package io.nativeforge.core.usecases

import io.nativeforge.core.build.diagnostics.Diagnostic
import io.nativeforge.core.build.diagnostics.Severity
import io.nativeforge.core.build.model.ArtifactKind
import io.nativeforge.core.build.model.BuildArtifact
import io.nativeforge.core.build.model.BuildEvent
import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.build.model.BuildResult
import io.nativeforge.core.common.NfError
import io.nativeforge.core.common.process.OutputStream
import io.nativeforge.core.packages.install.PackageLicense
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.toolchain.Toolchain
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.flowOf
import java.io.File

/** Packages that "install" at once; [failing] ones fail like a bad download. */
class FakePackages(
    installed: Set<String> = emptySet(),
    private val outdated: List<String> = emptyList(),
    private val failing: Set<String> = emptySet(),
    private val sizes: Map<String, Long> = emptyMap(),
    private val tools: Map<String, Map<String, File>> = emptyMap(),
    private val licenses: List<PackageLicense> = emptyList(),
) : ProjectPackages {
    val installed = installed.toMutableSet()
    val installCalls = mutableListOf<List<String>>()
    var bundledUpdates = 0

    override suspend fun updateBundled(): List<String> {
        bundledUpdates++
        return outdated
    }

    override fun isInstalled(name: String) = name in installed

    override fun install(names: List<String>): Flow<InstallEvent> = flow {
        installCalls += names
        emit(InstallEvent.Preparing("Resolving"))
        for (name in names) {
            val pkg = info(name)
            emit(InstallEvent.Downloading(pkg, 0, null))
            if (name in failing) {
                emit(InstallEvent.Failed(NfError.Io("Failed to install $name: checksum")))
                return@flow
            }
            emit(InstallEvent.Extracting(pkg))
            installed += name
            emit(InstallEvent.Installed(pkg))
        }
        emit(InstallEvent.Completed)
    }

    /** One dependency per installed package, so a test sees which packages the build got. */
    override fun nativeDependencies(names: List<String>) =
        names.filter { it in installed }.map {
            NativeDependency(name = it, includeDirectories = listOf(File("/libs/$it/include")), tools = tools[it].orEmpty())
        }

    override fun licenses(names: List<String>) = licenses.filter { it.name in names }

    override fun downloadSize(name: String): Long? = sizes[name]

    companion object {
        fun info(name: String) = PackageInfo(
            name = name, version = "1", architecture = "aarch64", downloadUrl = "https://example.invalid/$name",
            format = ArchiveFormat.ZIP, target = InstallTarget.ISOLATED, sourceId = "bundled",
        )
    }
}

/** Records every build request; the build makes [program], or fails with an undefined symbol when null. */
class FakeBuilds(private val program: File? = null, private val success: Boolean = program != null) {
    val requests = mutableListOf<BuildRequest>()

    fun run(request: BuildRequest): Flow<BuildEvent> {
        requests += request
        val artifact = program?.let { BuildArtifact(it, ArtifactKind.EXECUTABLE, emptyList()) }
        return flowOf(
            BuildEvent.Output(OutputStream.STDOUT, "compiling"),
            *(if (success) emptyArray() else arrayOf(BuildEvent.DiagnosticReported(Diagnostic(Severity.ERROR, "undefined symbol: SDL_Init")))),
            BuildEvent.Finished(BuildResult(success, artifact, emptyList(), 10)),
        )
    }
}

class TestToolchain(root: File) : Toolchain {
    override val abi = Abi.ARM64_V8A
    override val apiLevel = 24
    override val cCompiler = File(root, "bin/clang")
    override val cxxCompiler = File(root, "bin/clang++")
    override val cmake = File(root, "bin/cmake")
    override val ninja = File(root, "bin/ninja")
    override val make = File(root, "bin/make")
    override val shell = File("/system/bin/sh")
    override fun environment() = emptyMap<String, String>()
    override fun baseCompileFlags() = emptyList<String>()
    override fun baseLinkFlags() = emptyList<String>()
    override fun runtimeLibraries() = emptyList<File>()
    override fun missingComponents() = emptyList<String>()
}
