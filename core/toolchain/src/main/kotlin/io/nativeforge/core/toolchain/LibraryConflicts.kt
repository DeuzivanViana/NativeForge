package io.nativeforge.core.toolchain

import java.io.File

/**
 * Libraries that Termux's prefix and Android both have under one file name, and the environment
 * that lets a program use libraries from both.
 *
 * The toolchain's environment puts the prefix's `lib/` on `LD_LIBRARY_PATH`, because Termux
 * libraries look for each other there. Bionic searches that path first even for the libraries
 * that Android's own libraries need. Termux's xz installs `liblzma.so`, and Android has a
 * `liblzma.so` of its own (the LZMA SDK, other functions): a program that loads Android's
 * graphics libraries pulled in libunwindstack, which got Termux's copy and stopped with
 * `cannot locate symbol "CrcGenerateTable"`. Meson runs such a program before every build of a
 * full-screen project, so its setup failed.
 *
 * The system copy of a clashing name is preloaded, so every later lookup of that name finds it
 * first, when that is safe for Termux's own programs: Termux's copy has another soname (no Termux
 * program loads it by the bare file name) and the two copies export no symbol in common (the
 * preloaded copy cannot replace a function a Termux program calls).
 */
class LibraryConflicts(
    private val prefixLibraries: File,
    private val systemLibraries: File,
) {

    /** File names whose system copy is loaded first, sorted. */
    fun systemFirst(): List<String> {
        val names = prefixLibraries.list()?.filter { it.startsWith("lib") && it.endsWith(".so") }.orEmpty()
        return names.sorted().filter { name ->
            val system = File(systemLibraries, name)
            val termux = File(prefixLibraries, name)
            system.isFile && termux.isFile && safeToPreload(name, termux, system)
        }
    }

    private fun safeToPreload(name: String, termux: File, system: File): Boolean {
        val soname = ElfDynamicInfo.read(termux)?.soname ?: return false
        if (soname == name) return false
        val termuxSymbols = ElfSymbols.exported(termux) ?: return false
        val systemSymbols = ElfSymbols.exported(system) ?: return false
        return termuxSymbols.none(systemSymbols::contains)
    }

    /**
     * [base] with `LD_PRELOAD` set for [systemFirst], except names the program itself links
     * ([needed], its `DT_NEEDED` entries): a program built against Termux's xz keeps Termux's
     * liblzma. A preload already in [base] comes after.
     */
    fun environment(base: Map<String, String>, needed: Collection<String>): Map<String, String> {
        val preload = systemFirst().filterNot { it in needed }.map { File(systemLibraries, it).path }
        if (preload.isEmpty()) return base
        val existing = base["LD_PRELOAD"]?.split(' ', ':')?.filter(String::isNotEmpty).orEmpty()
        return base + ("LD_PRELOAD" to (preload + existing).distinct().joinToString(":"))
    }
}
