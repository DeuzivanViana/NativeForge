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

    /** [relative] resolved under [root], or null when it would point outside it. */
    fun resolveInside(root: File, relative: String): File? {
        if (relative.isBlank()) return null
        val file = File(root, relative.trim())
        val base = root.canonicalPath
        val canonical = file.canonicalPath
        return file.takeIf { canonical == base || canonical.startsWith(base + File.separator) }
    }

    /**
     * Writes [text] so that [file] holds either the old or the new content, never half of it
     * (a crash, a full disk or the process being killed mid-save): the text goes to a temporary
     * file in the same folder, which then replaces [file] with an atomic rename. The executable
     * bit is kept. A symbolic link is written through, so the link itself stays.
     */
    fun writeTextAtomically(file: File, text: String) {
        val path = file.toPath()
        if (Files.isSymbolicLink(path)) {
            file.writeText(text)
            return
        }
        val dir = file.absoluteFile.parentFile ?: throw IOException("No parent folder: $file")
        dir.mkdirs()
        // A name of its own per write: two saves of one file at the same time (an auto save
        // and an explicit save) must not write into the same temporary file.
        val temp = File(dir, ".${file.name}.${Thread.currentThread().id}-${System.nanoTime()}.nf-save")
        try {
            // Synced before the rename: on f2fs and ext4 without auto_da_alloc, a power cut right
            // after a rename of unsynced data can leave an empty file in place of both versions.
            java.io.FileOutputStream(temp).use { out ->
                out.write(text.toByteArray(Charsets.UTF_8))
                out.fd.sync()
            }
            if (file.canExecute()) temp.setExecutable(true, false)
            try {
                Files.move(temp.toPath(), path, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE)
            } catch (e: AtomicMoveNotSupportedException) {
                Files.move(temp.toPath(), path, StandardCopyOption.REPLACE_EXISTING)
            }
        } finally {
            temp.delete()
        }
    }
}
