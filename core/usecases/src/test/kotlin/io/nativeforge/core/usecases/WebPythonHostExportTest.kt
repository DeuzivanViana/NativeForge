package io.nativeforge.core.usecases

import io.nativeforge.core.build.BuildExecutor
import io.nativeforge.core.build.BuildService
import io.nativeforge.core.build.system.BuildSystemRegistry
import io.nativeforge.core.common.process.JvmProcessRunner
import io.nativeforge.core.export.web.WebExporter
import io.nativeforge.core.packages.model.InstallEvent
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.toolchain.Abi
import io.nativeforge.core.toolchain.NativeDependency
import io.nativeforge.core.toolchain.Toolchain
import io.nativeforge.core.toolchain.ToolchainLayout
import io.nativeforge.core.toolchain.WasiToolchain
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emptyFlow
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import org.junit.Assume.assumeTrue
import java.io.File
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertIs
import kotlin.test.assertTrue

/**
 * Exports the Cython examples to the web for real, with a wasi-sdk release in place of the
 * phone's clang and wasi-libc. Runs only when these point at what
 * `ONLY="python-wasi cython" packages/build-android-libs.sh` leaves in its work folder:
 * NATIVEFORGE_WASI_SDK (`src/wasi-sdk-...`), NATIVEFORGE_PYTHON_WASI (`stage/all/python-wasi`)
 * and NATIVEFORGE_CYTHON_PY (`stage/all/cython/share/cython/cython.py`).
 * NATIVEFORGE_WEB_OUT keeps the pages, to open them in a browser.
 */
class WebPythonHostExportTest {

    private val sdk = System.getenv("NATIVEFORGE_WASI_SDK")?.let(::File)
    private val python = System.getenv("NATIVEFORGE_PYTHON_WASI")?.let(::File)
    private val cython = System.getenv("NATIVEFORGE_CYTHON_PY")?.let(::File)
    private val root: File = Files.createTempDirectory("nf-web-python").toFile()
    private val output = System.getenv("NATIVEFORGE_WEB_OUT")?.let(::File) ?: File(root, "exports")

    private class HostToolchain(private val bin: File, override val python: File) : Toolchain {
        override val abi = Abi.X86_64
        override val apiLevel = 24
        override val cCompiler = File(bin, "clang")
        override val cxxCompiler = File(bin, "clang++")
        override val cmake = File(bin, "cmake")
        override val ninja = File(bin, "ninja")
        override val make = File(bin, "make")
        override val shell = File("/bin/sh")
        override val supportsSplitDwarf = true
        override val supportsThinLto = true
        override val parallelJobs = 4
        override fun environment() = mapOf("PATH" to System.getenv("PATH").orEmpty())
        override fun baseCompileFlags() = emptyList<String>()
        override fun baseLinkFlags() = emptyList<String>()
        override fun runtimeLibraries() = emptyList<File>()
        override fun missingComponents() = emptyList<String>()
    }

    private inner class HostPackages : ProjectPackages {
        override suspend fun updateBundled() = emptyList<String>()
        override fun isInstalled(name: String) = true
        override fun install(names: List<String>): Flow<InstallEvent> = emptyFlow()
        override fun licenses(names: List<String>) = emptyList<io.nativeforge.core.packages.install.PackageLicense>()
        override fun downloadSize(name: String): Long? = null
        override fun nativeDependencies(names: List<String>) = names.mapNotNull {
            when (it) {
                WasiToolchain.PYTHON_PACKAGE -> NativeDependency(
                    it,
                    includeDirectories = File(python!!, "include").listFiles().orEmpty().toList(),
                    libraryDirectories = listOf(File(python, "lib")),
                    linkLibraries = File(python, "lib").listFiles().orEmpty().map { lib -> lib.name.removePrefix("lib").removeSuffix(".a") },
                )
                WasiToolchain.CYTHON_PACKAGE -> NativeDependency(it, tools = mapOf("cython" to cython!!))
                else -> null
            }
        }
    }

    private fun export(templateId: String, release: Boolean) = runBlocking {
        assumeTrue(sdk?.isDirectory == true && python?.isDirectory == true && cython?.isFile == true)
        val layout = ToolchainLayout(File(root, "files"))
        layout.ensureDirectories()
        Files.createSymbolicLink(layout.wasiSysroot.toPath().also { Files.createDirectories(it.parent) }, File(sdk!!, "share/wasi-sysroot").toPath())
        Files.createSymbolicLink(File(layout.binDir, "wasm-ld").toPath(), File(sdk, "bin/wasm-ld").toPath())
        val host = HostToolchain(File(sdk, "bin"), listOf("/usr/bin/python3", "/usr/local/bin/python3").map(::File).first { it.exists() })

        val generated = ProjectTemplates.all.first { it.id == templateId }.generate(templateId)
        val project = Project(File(root, templateId), generated.config)
        generated.files.forEach { (path, text) -> File(project.root, path).apply { parentFile.mkdirs(); writeText(text) } }

        val useCase = ExportWebUseCase(
            toolchain = host,
            wasi = { WasiToolchain(host, layout) },
            packages = HostPackages(),
            isTrusted = { true },
            runBuild = BuildService(BuildSystemRegistry.default(), BuildExecutor(JvmProcessRunner()))::build,
            licenseNotices = { _, _ -> "" },
            packageWeb = WebExporter()::export,
        )
        val last = useCase.export(project, project.config.export.copy(releaseBuild = release), output).toList().last()
        assertTrue(assertIs<WebExportEvent.Done>(last, last.toString()).export.page.isFile)
    }

    @Test
    fun `the Cython example exports`() = export("cython-mandelbrot", release = true)

    @Test
    fun `the Cython example exports as a debug build`() = export("cython-mandelbrot", release = false)

    @Test
    fun `the C program with embedded Python exports`() = export("cython-quanta", release = true)
}
