package io.nativeforge.core.project

import io.nativeforge.core.project.model.Project
import io.nativeforge.core.project.model.SourceFiles
import java.io.File
import java.io.OutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/**
 * Packs a project's source as a `.zip` to keep or share outside the IDE: everything the
 * user wrote (sources, headers, build scripts, assets, `nativeforge.json`, dotfiles such as
 * `.gitignore`) and nothing the IDE or the compiler generated.
 *
 * Left out: the build folder at the project's root, folders that only hold generated or
 * cached files at any depth (`.git`, `.cache`, `CMakeFiles`…), compiled binaries (ELF
 * objects, programs and libraries, `ar` archives) from in-tree Make builds, and symbolic
 * links (a link could leave the project or loop). Entries sit under a folder named after the
 * project, so extracting the archive gives one folder.
 */
object SourceArchive {

    /** Folders skipped at any depth. */
    val SKIPPED_DIRS = setOf(".git", ".cache", ".nativeforge", ".gradle", ".cxx", ".idea", "CMakeFiles", "node_modules")

    /** Folders skipped only directly under the project root, where NativeForge and CMake put build output. */
    val SKIPPED_ROOT_DIRS = setOf(Project.BUILD_DIR, "out")

    /** Generated files skipped wherever they are. */
    val SKIPPED_FILES = setOf("CMakeCache.txt", ".DS_Store")

    /** What [write] put in the archive. */
    data class Summary(val files: Int, val bytes: Long)

    /** File name to suggest for [project]'s archive. */
    fun fileName(project: Project): String = "${folderName(project.name)}.zip"

    /**
     * The files [write] packs, with their paths relative to [root] ('/'-separated), sorted.
     * [prebuiltLibraries] keeps `.a` and `.so` files, which a build of the project may link.
     */
    fun entries(root: File, prebuiltLibraries: Boolean = false): List<Pair<String, File>> {
        val result = mutableListOf<Pair<String, File>>()
        fun visit(dir: File, prefix: String) {
            dir.listFiles().orEmpty().sortedBy { it.name }.forEach { child ->
                if (SourceFiles.isSymlink(child)) return@forEach
                val path = prefix + child.name
                when {
                    child.isDirectory -> {
                        val skipped = child.name in SKIPPED_DIRS || (prefix.isEmpty() && child.name in SKIPPED_ROOT_DIRS)
                        if (!skipped) visit(child, "$path/")
                    }
                    child.isFile -> if (child.name !in SKIPPED_FILES && (prebuiltLibraries && isLibrary(child) || !isBinary(child))) result += path to child
                }
            }
        }
        visit(root, "")
        return result
    }

    /**
     * Writes [project]'s source to [output] as a zip and closes it. Paths in the archive start
     * with the project's name. Throws [java.io.IOException] when a file cannot be read or
     * the output cannot be written.
     */
    fun write(project: Project, output: OutputStream): Summary = write(project.root, project.name, output)

    /** [write] for a folder: entries go under `<folderName>/`. */
    fun write(root: File, folderName: String, output: OutputStream): Summary {
        val top = folderName(folderName)
        var files = 0
        var bytes = 0L
        val used = HashSet<String>()
        ZipOutputStream(output.buffered()).use { zip ->
            zip.putNextEntry(ZipEntry("$top/"))
            zip.closeEntry()
            for ((path, file) in entries(root)) {
                val entry = ZipEntry(uniqueName("$top/${entryPath(path)}", used)).apply { time = file.lastModified() }
                zip.putNextEntry(entry)
                bytes += file.inputStream().use { it.copyTo(zip) }
                zip.closeEntry()
                files++
            }
        }
        return Summary(files, bytes)
    }

    /** A static or shared library by its name, not an object file or a program. */
    fun isLibrary(file: File): Boolean = file.extension == "a" || file.extension == "so"

    /** Compiled output: ELF files (objects, programs, shared libraries) and static `ar` archives. */
    internal fun isBinary(file: File): Boolean {
        if (file.length() < 4) return false
        val head = ByteArray(8)
        val read = file.inputStream().use { it.read(head) }
        if (read >= 4 && head[0] == 0x7F.toByte() && head[1] == 'E'.code.toByte() && head[2] == 'L'.code.toByte() && head[3] == 'F'.code.toByte()) return true
        return read == 8 && String(head, Charsets.US_ASCII) == "!<arch>\n"
    }

    /**
     * [path] as it may appear in the archive. Linux allows `\` and control characters in file
     * names, and a project cloned from anywhere can hold a file named `..\..\evil.bat`: zip
     * tools on Windows read `\` as a folder separator and would write it outside the folder the
     * user extracts to. Those characters become `_`.
     */
    fun entryPath(path: String): String =
        path.split('/').joinToString("/") { segment -> segment.replace(Regex("""[\\\u0000-\u001F\u007F]"""), "_") }

    /** [name], or `name~2`, `name~3`... when a cleaned name already went in. */
    private fun uniqueName(name: String, used: MutableSet<String>): String {
        if (used.add(name)) return name
        var n = 2
        while (!used.add("$name~$n")) n++
        return "$name~$n"
    }

    /** [name] as a folder or file name that every system accepts. */
    fun folderName(name: String): String =
        name.trim().replace(Regex("""[\\/:*?"<>|\u0000-\u001F]"""), "_").trim('.', ' ').ifEmpty { "project" }
}
