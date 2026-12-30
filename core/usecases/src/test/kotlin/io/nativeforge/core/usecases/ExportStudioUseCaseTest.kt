package io.nativeforge.core.usecases

import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.BuildMetadata
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.PackageInfo
import kotlin.test.Test
import kotlin.test.assertEquals

class ExportStudioUseCaseTest {
    private fun entry(name: String, architecture: String = "aarch64", depends: List<String> = emptyList(), tools: Map<String, String> = emptyMap()) = PackageInfo(
        name = name,
        version = "1.0",
        architecture = architecture,
        depends = depends,
        downloadUrl = "asset:packages/$architecture/$name.tar.xz",
        sha256 = "$name-$architecture",
        format = ArchiveFormat.TAR_XZ,
        target = InstallTarget.ISOLATED,
        build = BuildMetadata(tools = tools),
    )

    @Test
    fun `packages come after what they depend on, for every architecture`() {
        val index = listOf(
            entry("image", depends = listOf("sdl (>= 3.0)")),
            entry("image", "arm", listOf("sdl (>= 3.0)")),
            entry("sdl"),
            entry("sdl", "arm"),
        )
        val (packages, missing) = ExportStudioUseCase.resolve(emptyList(), listOf("image"), index)
        assertEquals(listOf("sdl", "image"), packages.map { it.name })
        assertEquals(setOf("aarch64", "arm"), packages.first().archives.keys)
        assertEquals("arm/sdl.tar.xz", packages.first().archives.getValue("arm").path)
        assertEquals("sdl-arm", packages.first().archives.getValue("arm").sha256)
        assertEquals(emptyList(), missing)
    }

    @Test
    fun `what only exists on the phone is named`() {
        val index = listOf(entry("cython", "all", tools = mapOf("cython" to "cython.py")), entry("meson", "all", tools = mapOf("meson" to "meson.py")))
        val (packages, missing) = ExportStudioUseCase.resolve(listOf("meson"), listOf("libcurl", "cython", "libcurl"), index)
        assertEquals(listOf("meson"), packages.map { it.name })
        assertEquals(listOf("libcurl", "cython"), missing)
    }
}
