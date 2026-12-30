package io.nativeforge.core.usecases

import io.nativeforge.core.common.Outcome
import io.nativeforge.core.export.AbiBinaries
import io.nativeforge.core.export.ApkExporter
import io.nativeforge.core.export.ExportRequest
import io.nativeforge.core.export.license.LicenseCatalog
import io.nativeforge.core.export.signing.ApksigSigningEngine
import io.nativeforge.core.export.signing.CertificateGenerator
import io.nativeforge.core.export.signing.DistinguishedName
import io.nativeforge.core.export.studio.StudioProjectExporter
import io.nativeforge.core.packages.source.PackageIndex
import io.nativeforge.core.project.FileSystemProjectRepository
import io.nativeforge.core.project.model.BuildSystemKind
import io.nativeforge.core.project.model.ExportSettings
import io.nativeforge.core.project.model.Language
import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.template.ProjectTemplates
import io.nativeforge.core.toolchain.Abi
import kotlinx.coroutines.test.runTest
import kotlinx.serialization.json.Json
import java.io.File
import java.nio.file.Files
import java.util.zip.ZipFile
import kotlin.test.Test
import kotlin.test.assertIs

/**
 * Exports templates with the real Android Studio template, for `.github/scripts/build-studio-projects.py`,
 * which builds them with Gradle. Runs only when NF_STUDIO_TEMPLATE points at `studio-template.zip`;
 * NF_STUDIO_PROJECTS lists `<template>[:<build system>[:<language>]]`, separated by commas,
 * and the zips go to NF_STUDIO_OUT. With NF_RUNTIME_TEMPLATE (the app's `template.apk`), NativeForge's own
 * APK of the same project and settings goes there too, with an empty program, for comparing the two.
 */
class RealStudioExportTest {
    @Test
    fun `exports the listed templates`() = runTest {
        val template = System.getenv("NF_STUDIO_TEMPLATE")?.let(::File)?.takeIf { it.isFile } ?: return@runTest
        val out = File(requireNotNull(System.getenv("NF_STUDIO_OUT"))).apply { mkdirs() }
        val legal = File("../../app/src/main/assets/legal")
        val catalog = LicenseCatalog.parse(File(legal, "components.json").readText()) { File(legal, "texts/$it").readText() }
        val useCase = ExportStudioUseCase(ExportLicenses({ catalog }, FakePackages())::forStudio, StudioProjectExporter()::export)
        val workspace = Files.createTempDirectory("studio").toFile()
        try {
            for (item in requireNotNull(System.getenv("NF_STUDIO_PROJECTS")).split(',')) {
                val parts = item.trim().split(':')
                val source = ProjectTemplates.all.first { it.id == parts[0] }
                val defaults = source.defaultOptions()
                val language = parts.getOrNull(2)?.let { Language.valueOf(it.uppercase()) } ?: defaults.language
                val options = defaults.copy(
                    language = language,
                    standard = language.defaultStandard,
                    buildSystem = parts.getOrNull(1)?.takeIf { it.isNotEmpty() }?.let { BuildSystemKind.valueOf(it.uppercase()) } ?: defaults.buildSystem,
                )
                val name = item.trim().replace(':', '-')
                val project = FileSystemProjectRepository(workspace).create(name, source, options).let {
                    assertIs<Outcome.Success<Project>>(it).value
                }
                // Characters that XML, the resource compiler and Kotlin strings treat specially.
                val settings = project.config.export.copy(appName = "@$name \"R&D\" <\\n> \$x", versionName = "1.2\$beta", versionCode = 7, orientation = ExportSettings.Orientation.SENSOR_LANDSCAPE)
                val result = useCase.export(project, settings, { template }, out)
                assertIs<Outcome.Success<StudioExport>>(result, result.errorOrNull()?.message)
                val runtimeTemplate = System.getenv("NF_RUNTIME_TEMPLATE")?.let(::File) ?: continue
                val apk = ApkExporter(ApksigSigningEngine()).export(nativeForgeRequest(project, settings, template, runtimeTemplate, File(out, "$name.apk"), workspace))
                assertIs<Outcome.Success<File>>(apk, apk.errorOrNull()?.message)
            }
        } finally {
            workspace.deleteRecursively()
        }
    }

    /** The request [ExportAppUseCase] makes for an arm64 phone, with empty files as the program and its libraries. */
    private fun nativeForgeRequest(project: Project, settings: ExportSettings, studioTemplate: File, runtimeTemplate: File, output: File, folder: File): ExportRequest {
        val index = ZipFile(studioTemplate).use { zip ->
            zip.getInputStream(zip.getEntry(StudioProjectExporter.PACKAGE_INDEX)).bufferedReader().readText()
        }
        val packages = Json { ignoreUnknownKeys = true }.decodeFromString(PackageIndex.serializer(), index).packages
        // The order of a build: the C++ library, then the packages' own.
        val libraries = listOf("libc++_shared.so") + ExportStudioUseCase.resolve(emptyList(), project.config.packages, packages).first
            .flatMap { it.runtimeLibraries }.map { File(it).name }.distinct()
        fun empty(name: String) = File(folder, "lib/$name").apply { parentFile.mkdirs(); writeText("") }
        return ExportRequest(
            templateApk = runtimeTemplate,
            outputApk = output,
            settings = settings,
            binaries = listOf(AbiBinaries(Abi.ARM64_V8A, empty("libmain.so"), libraries.map(::empty))),
            runtime = project.config.runtime,
            arguments = project.config.runArguments,
            signingKey = signingKey,
            assetsDirectory = File(project.root, ApkExporter.BUNDLED_ASSETS_DIR).takeIf { settings.bundleAssets && it.isDirectory },
        )
    }

    private val signingKey by lazy { CertificateGenerator.generate(DistinguishedName("Test Key")) }
}
