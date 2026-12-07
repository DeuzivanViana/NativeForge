package io.nativeforge.core.build.system

import io.nativeforge.core.build.model.BuildRequest
import io.nativeforge.core.toolchain.AndroidSystemLibraries
import io.nativeforge.core.toolchain.ElfDynamicInfo
import java.io.File

/**
 * Turns `-lname` into the exact file to link when the library belongs to a package, so the
 * linker never searches for it.
 *
 * Searching is unreliable here: the toolchain folder (Termux's prefix) holds shared copies of
 * libraries that packages also provide, such as ncurses (`libformw.so`, soname `libformw.so.6`,
 * for bash and nano). clang's config file (`clang.cfg`) puts `-L<prefix>/lib` before every
 * command line option, so `-lformw` found Termux's copy instead of the package's `libformw.a`.
 * The program ran in the IDE, through the rpath, but the exported app has no Termux files and
 * stopped with `library "libformw.so.6" not found`.
 *
 * Rules, the same as the linker's within one folder:
 * - the packages' library folders are looked at in search order (the order of the `-L` flags);
 * - in a folder, `libname.so` wins over `libname.a`, as with `-l`, but only a shared library
 *   with a soname: linked by path, one without a soname would be recorded by that path;
 * - a name no package has stays `-lname` (system libraries: `-lEGL`, `-llog`...), except the
 *   system libraries in [AndroidSystemLibraries.SHADOWED_BY_TERMUX], which are linked against
 *   the device's own copy when it exists.
 */
internal class PackageLibraries(
    request: BuildRequest,
    private val systemDirectory: File = AndroidSystemLibraries.directory(request.toolchain.abi),
) {
    /** Library folders in the order of the `-L` flags in [CompilerFlags.linkOptions]. */
    private val folders = request.dependencies.asReversed().flatMap { it.libraryDirectories }
    private val resolved = HashMap<String, String>()

    /** The argument that links library [name]: a file path, or `-l<name>`. */
    fun link(name: String): String = resolved.getOrPut(name) { find(name)?.path ?: "-l$name" }

    /** [flag] with `-lname` replaced as in [link]; other flags (including `-l:file`) unchanged. */
    fun rewrite(flag: String): String =
        if (flag.length > 2 && flag.startsWith("-l") && flag[2] != ':') link(flag.substring(2)) else flag

    /** Package libraries that `-lname` would pick, by name (for wrapper scripts). */
    fun packageLibraries(): Map<String, File> {
        val names = folders.flatMap { dir ->
            dir.listFiles().orEmpty().mapNotNull { LIBRARY_FILE.matchEntire(it.name)?.groupValues?.get(1) }
        }.distinct()
        return names.mapNotNull { name -> find(name)?.let { name to it } }.toMap()
    }

    private fun find(name: String): File? {
        if (name.isEmpty() || '/' in name) return null
        for (dir in folders) {
            val shared = File(dir, "lib$name.so")
            if (shared.isFile && ElfDynamicInfo.read(shared)?.soname != null) return shared
            val static = File(dir, "lib$name.a")
            if (static.isFile) return static
        }
        if (name in AndroidSystemLibraries.SHADOWED_BY_TERMUX) {
            return File(systemDirectory, "lib$name.so").takeIf { it.isFile }
        }
        return null
    }

    private companion object {
        val LIBRARY_FILE = Regex("lib(.+)\\.(so|a)")
    }
}
