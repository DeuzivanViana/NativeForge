package io.nativeforge.core.common

import java.io.File
import java.io.IOException
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.FileVisitResult
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.SimpleFileVisitor
import java.nio.file.StandardCopyOption
import java.nio.file.attribute.BasicFileAttributes

/**
 * File helpers that never follow symbolic links. Kotlin's `deleteRecursively` and
 * `walkTopDown` enter linked folders, so deleting a project that contains a link to
 * another folder would delete that folder's contents too.
 */
object SafeFiles {

    fun isSymlink(file: File): Boolean = Files.isSymbolicLink(file.toPath())

    /** Deletes [root] and everything below it; links are removed, never followed. */
    fun deleteTree(root: File): Boolean {
        val path = root.toPath()
        if (!Files.exists(path) && !Files.isSymbolicLink(path)) return true
        return try {
            if (Files.isSymbolicLink(path) || !Files.isDirectory(path)) {
                Files.delete(path)
            } else {
                Files.walkFileTree(path, object : SimpleFileVisitor<Path>() {
                    override fun visitFile(file: Path, attrs: BasicFileAttributes): FileVisitResult {
                        Files.delete(file)
                        return FileVisitResult.CONTINUE
                    }

                    override fun postVisitDirectory(dir: Path, exc: IOException?): FileVisitResult {
                        Files.delete(dir)
                        return FileVisitResult.CONTINUE
                    }
                })
            }
            true
        } catch (_: IOException) {
            false
        }
    }

    /**
     * Regular files below [root] (sorted), skipping links and anything whose real
     * location is outside [root]. A [root] that is itself a link gives nothing: `assets`
     * linked to another folder would otherwise pull that folder (signing keys, say) into an
     * exported app.
     */
    fun regularFiles(root: File): List<File> {
        if (!root.isDirectory || isSymlink(root)) return emptyList()
        val base = root.canonicalPath + File.separator
        return root.walkTopDown()
            .onEnter { it == root || !isSymlink(it) }
            .filter { it.isFile && !isSymlink(it) && it.canonicalPath.startsWith(base) }
            .sortedBy { it.path }
            .toList()
    }

    /**
     * [relative] resolved under [root], or null when it would point outside it. That includes a
     * link whose target does not exist yet: writing to it would create a file outside [root].
     */
    fun resolveInside(root: File, relative: String): File? {
        if (relative.isBlank()) return null
        val file = File(root, relative.trim())
        val base = root.canonicalPath
        fun inside(path: String) = path == base || path.startsWith(base + File.separator)
        if (!inside(file.canonicalPath)) return null
        // The canonical path of something that does not exist keeps its links as they are.
        if (!file.exists() && !inside(followLinks(File(base), relative.trim()) ?: return null)) return null
        return file
    }

    /** Where [relative] leads from [base] (a canonical folder) with every link followed, existing or not; null for a loop. */
    private fun followLinks(base: File, relative: String): String? {
        val names = ArrayDeque(relative.split('/'))
        var current: Path = base.toPath()
        var links = 0
        while (names.isNotEmpty()) {
            val name = names.removeFirst()
            if (name.isEmpty() || name == ".") continue
            if (name == "..") {
                current = current.parent ?: current
                continue
            }
            val next = current.resolve(name)
            if (!Files.isSymbolicLink(next)) {
                current = next
                continue
            }
            if (++links > MAX_LINKS) return null
            val target = Files.readSymbolicLink(next)
            if (target.isAbsolute) current = target.root
            names.addAll(0, target.map { it.toString() })
        }
        return current.toString()
    }

    /** Links followed in one path before it counts as a loop, as in Linux. */
    private const val MAX_LINKS = 40

    /**
     * Writes [text] as UTF-8 so that [file] holds either the old or the new content, never half of
     * it. See [writeBytesAtomically].
     */
    fun writeTextAtomically(file: File, text: String) = writeBytesAtomically(file, text.toByteArray(Charsets.UTF_8))

    /**
     * Writes [bytes] so that [file] holds either the old or the new content, never half of it
     * (a crash, a full disk or the process being killed mid-save): the bytes go to a temporary
     * file in the same folder, which then replaces [file] with an atomic rename. The permissions
     * of an existing [file] are kept (all POSIX permissions where the file system has them, the
     * executable bit at least), so an edited build script stays executable. A symbolic link is
     * written through, so the link itself stays. Missing parent folders are created.
     */
    fun writeBytesAtomically(file: File, bytes: ByteArray) {
        val path = file.toPath()
        if (Files.isSymbolicLink(path)) {
            file.writeBytes(bytes)
            return
        }
        val dir = file.absoluteFile.parentFile ?: throw IOException("No parent folder: $file")
        dir.mkdirs()
        // A name of its own per write: two saves of one file at the same time (an auto save
        // and an explicit save) must not write into the same temporary file. The ".nf-save"
        // suffix is the one the project explorer's watcher ignores.
        val temp = File(dir, ".${file.name}.${Thread.currentThread().id}-${System.nanoTime()}.nf-save")
        try {
            // Synced before the rename: on f2fs and ext4 without auto_da_alloc, a power cut right
            // after a rename of unsynced data can leave an empty file in place of both versions.
            java.io.FileOutputStream(temp).use { out ->
                out.write(bytes)
                out.fd.sync()
            }
            copyPermissions(file, temp)
            try {
                Files.move(temp.toPath(), path, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
            } catch (e: AtomicMoveNotSupportedException) {
                Files.move(temp.toPath(), path, StandardCopyOption.REPLACE_EXISTING)
            }
        } finally {
            temp.delete()
        }
    }

    /**
     * Writes [text] (UTF-8, atomically, see [writeTextAtomically]) only when [file] does not
     * already hold exactly that content, so an unchanged generated file keeps its modification
     * time and nothing that watches it rebuilds or reindexes. True when the file was written.
     */
    fun writeTextIfChanged(file: File, text: String): Boolean {
        val bytes = text.toByteArray(Charsets.UTF_8)
        val unchanged = file.isFile && file.length() == bytes.size.toLong() &&
            try {
                file.readBytes().contentEquals(bytes)
            } catch (_: IOException) {
                false
            }
        if (unchanged) return false
        writeBytesAtomically(file, bytes)
        return true
    }

    /** Gives [target] the permissions of the existing regular file [source], if there is one. */
    private fun copyPermissions(source: File, target: File) {
        if (!source.isFile) return
        val copied = try {
            Files.setPosixFilePermissions(target.toPath(), Files.getPosixFilePermissions(source.toPath()))
            true
        } catch (_: UnsupportedOperationException) {
            false
        } catch (_: IOException) {
            false
        } catch (_: SecurityException) {
            false
        }
        if (!copied && source.canExecute()) target.setExecutable(true, false)
    }
}
