package io.nativeforge.core.toolchain

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class ProgramEnvironmentTest {

    private val base = mapOf("LD_LIBRARY_PATH" to "/data/prefix/lib", "HOME" to "/data/home")

    @Test
    fun `system liblzma is preloaded so system libraries do not get Termux's copy`() {
        val env = ProgramEnvironment.console(base, Abi.ARM64_V8A, needed = listOf("libandroid.so", "liblog.so"), exists = { true })
        assertEquals("/system/lib64/liblzma.so", env["LD_PRELOAD"])
        assertEquals("/data/prefix/lib", env["LD_LIBRARY_PATH"])
    }

    @Test
    fun `32-bit programs use the 32-bit system library folder`() {
        val env = ProgramEnvironment.console(base, Abi.ARMEABI_V7A, needed = emptyList(), exists = { true })
        assertEquals("/system/lib/liblzma.so", env["LD_PRELOAD"])
    }

    @Test
    fun `a program linked with Termux's liblzma keeps it`() {
        val env = ProgramEnvironment.console(base, Abi.ARM64_V8A, needed = listOf("liblzma.so"), exists = { true })
        assertNull(env["LD_PRELOAD"])
    }

    @Test
    fun `nothing is preloaded when the system has no such library`() {
        assertEquals(base, ProgramEnvironment.console(base, Abi.X86_64, needed = emptyList(), exists = { false }))
    }

    @Test
    fun `an existing preload is kept after the system libraries`() {
        val env = ProgramEnvironment.console(base + ("LD_PRELOAD" to "/data/hook.so"), Abi.X86_64, emptyList(), exists = { true })
        assertEquals("/system/lib64/liblzma.so:/data/hook.so", env["LD_PRELOAD"])
    }
}
