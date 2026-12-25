package io.nativeforge.core.export

import io.nativeforge.core.toolchain.AndroidSystemLibraries
import io.nativeforge.core.toolchain.ElfDynamicInfo
import io.nativeforge.core.toolchain.ElfPageAlignment
import java.io.File

/**
 * Picks the shared libraries an exported program really loads. A build passes every library
 * of every declared package (and libc++_shared); an APK only needs the ones reachable from the
 * program, which keeps exported apps small.
 *
 * A library is kept when its file name or soname appears in the program, or in a library
 * already kept. That covers DT_NEEDED entries (the names sit in the dynamic string table) and
 * libraries opened with `dlopen("libvorbisfile.so")` by a string literal, as SDL_mixer does
 * for its codecs. The library order is kept, since it is the preload order.
 */
object RuntimeLibraries {

    fun required(program: File, candidates: List<File>): List<File> {
        if (candidates.isEmpty()) return candidates
        // Not an ELF file we understand: keep everything rather than break the app.
        if (ElfDynamicInfo.read(program) == null) return candidates
        val names = candidates.associateWith { lib -> setOfNotNull(lib.name, ElfDynamicInfo.read(lib)?.soname) }
        val kept = LinkedHashSet<File>()
        val pending = ArrayDeque<File>().apply { add(program) }
        while (pending.isNotEmpty()) {
            // Latin-1 maps each byte to one char, so names are found wherever they are stored.
            val content = String(pending.removeFirst().readBytes(), Charsets.ISO_8859_1)
            for (lib in candidates) {
                if (lib !in kept && names.getValue(lib).any(content::contains)) {
                    kept += lib
                    pending += lib
                }
            }
        }
        return candidates.filter { it in kept }
    }

    /**
     * The `DT_NEEDED` entries of [program] and [bundled] that nothing in the app provides: not
     * a bundled library (by file name or soname), not one of the runtime's own libraries
     * ([provided]) and not a library of Android itself. Such a program builds and runs in the
     * IDE, where the toolchain's folder is on the rpath, but an exported app stops at once with
     * `CANNOT LINK EXECUTABLE ... library "libformw.so.6" not found`. Empty when the program is
     * not an ELF file this can read.
     */
    fun missing(program: File, bundled: List<File>, provided: Set<String> = emptySet()): List<String> {
        val programInfo = ElfDynamicInfo.read(program) ?: return emptyList()
        val infos = bundled.map { it to ElfDynamicInfo.read(it) }
        val available = provided + AndroidSystemLibraries.FILE_NAMES + infos.flatMap { (file, info) -> listOfNotNull(file.name, info?.soname) }
        return (programInfo.needed + infos.flatMap { it.second?.needed.orEmpty() })
            .distinct()
            .filterNot { it in available }
    }

    /**
     * File names of [program] and of the [candidates] an export bundles with it that do not work
     * with 16 KB memory pages (see [ElfPageAlignment]). NativeForge's own libraries and what its
     * compiler links do; a prebuilt library of the project, or a linker flag, may not.
     */
    fun notReadyFor16Kb(program: File, candidates: List<File>): List<String> =
        (listOf(program) + required(program, candidates)).filter { ElfPageAlignment.isReady(it) == false }.map { it.name }.distinct()
}
