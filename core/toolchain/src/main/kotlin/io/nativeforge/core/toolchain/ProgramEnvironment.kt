package io.nativeforge.core.toolchain

import java.io.File

/**
 * Environment for running a built console program in the terminal.
 *
 * The toolchain's environment puts the prefix's `lib/` on `LD_LIBRARY_PATH`, because Termux
 * libraries look for each other under Termux's own prefix. That folder also holds Termux's
 * `liblzma.so` (xz), which has the same file name as the system's `liblzma.so` (the LZMA SDK)
 * but other functions. A program that uses Android's libraries (libandroid for sensors, for
 * example) loads system libraries such as libunwindstack, which then got Termux's copy and
 * failed with `cannot locate symbol "Xzs_Construct"`. The system's copies of those libraries
 * are preloaded, so every later lookup by that name finds them first.
 */
object ProgramEnvironment {

    /** File names that Termux packages share with system libraries that have another API. */
    internal val SYSTEM_FIRST = listOf("liblzma.so")

    /**
     * [base] (the toolchain's environment) with `LD_PRELOAD` set for the system libraries in
     * [SYSTEM_FIRST], except those the program itself links ([needed], its `DT_NEEDED`
     * entries): a program built against Termux's xz keeps Termux's liblzma.
     */
    fun console(
        base: Map<String, String>,
        abi: Abi,
        needed: Collection<String>,
        exists: (File) -> Boolean = File::isFile,
    ): Map<String, String> {
        val systemLibraries = File(if (abi.is64Bit) "/system/lib64" else "/system/lib")
        val preload = SYSTEM_FIRST
            .filterNot { it in needed }
            .map { File(systemLibraries, it) }
            .filter(exists)
            .map(File::getPath)
        if (preload.isEmpty()) return base
        val existing = base["LD_PRELOAD"]?.split(' ', ':')?.filter(String::isNotEmpty).orEmpty()
        return base + ("LD_PRELOAD" to (preload + existing).distinct().joinToString(":"))
    }

    private val Abi.is64Bit: Boolean get() = this == Abi.ARM64_V8A || this == Abi.X86_64
}
