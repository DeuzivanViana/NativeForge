package io.nativeforge.core.packages.install

import io.nativeforge.core.packages.model.ArchiveFormat
import org.apache.commons.compress.archivers.ArchiveEntry
import org.apache.commons.compress.archivers.ArchiveInputStream
import org.apache.commons.compress.archivers.ar.ArArchiveInputStream
import org.apache.commons.compress.archivers.tar.TarArchiveEntry
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import org.apache.commons.compress.archivers.zip.ZipArchiveInputStream
import org.apache.commons.compress.compressors.gzip.GzipCompressorInputStream
import org.apache.commons.compress.compressors.xz.XZCompressorInputStream
import java.io.File
import java.io.FilterInputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.nio.file.Files
import java.nio.file.Paths
import java.nio.file.StandardCopyOption
import java.nio.file.StandardOpenOption

/**
 * Extracts package archives. Every entry path is passed through a mapper (to strip
 * prefixes such as `data/data/com.termux/files/usr/`) and checked so that no
 * entry escapes the destination directory.
 *
 * A file is written beside its target and renamed over it. An upgrade replaces programs and
 * libraries that are running (bash, libc++, clangd): writing into those files fails with "Text
 * file busy" or crashes whoever has them mapped, while after a rename they keep the old file.
 * An install cut short leaves the old or the new version of each file, never half of one.
 */
open class ArchiveExtractor {

    /**
     * @param onRead called with the bytes of [archive] read so far, for progress; must not block.
     * @param pathMapper maps an archive path to a path relative to [destination],
     *   or returns null to skip the entry.
     * @return installed paths relative to [destination].
     */
    open fun extract(
        archive: File,
        format: ArchiveFormat,
        destination: File,
        onRead: (Long) -> Unit = {},
        pathMapper: (String) -> String? = { it },
    ): List<String> {
        destination.mkdirs()
        return CountingInputStream(archive.inputStream(), onRead).buffered().use { input ->
            when (format) {
                ArchiveFormat.DEB -> extractDeb(input, destination, pathMapper)
                ArchiveFormat.TAR_XZ -> extractTar(XZCompressorInputStream(input), destination, pathMapper)
                ArchiveFormat.TAR_GZ -> extractTar(GzipCompressorInputStream(input), destination, pathMapper)
                ArchiveFormat.ZIP -> extractEntries(ZipArchiveInputStream(input), destination, pathMapper)
            }
        }
    }

    private fun extractDeb(input: InputStream, destination: File, pathMapper: (String) -> String?): List<String> {
        val ar = ArArchiveInputStream(input)
        while (true) {
            val entry = ar.nextEntry ?: break
            val name = entry.name
            if (name.startsWith("data.tar")) {
                val payload: InputStream = when {
                    name.endsWith(".xz") -> XZCompressorInputStream(ar)
                    name.endsWith(".gz") -> GzipCompressorInputStream(ar)
                    name == "data.tar" -> ar
                    else -> throw IOException("Unsupported .deb payload compression: $name")
                }
                return extractTar(payload, destination, pathMapper)
            }
        }
        throw IOException("No data.tar member found in .deb archive")
    }

    private fun extractTar(input: InputStream, destination: File, pathMapper: (String) -> String?) =
        extractEntries(TarArchiveInputStream(input), destination, pathMapper)

    private fun <E : ArchiveEntry> extractEntries(
        archive: ArchiveInputStream<E>,
        destination: File,
        pathMapper: (String) -> String?,
    ): List<String> {
        val installed = mutableListOf<String>()
        val root = destination.canonicalFile
        while (true) {
            val entry = archive.nextEntry ?: break
            val relative = pathMapper(normalize(entry.name))?.takeIf { it.isNotEmpty() } ?: continue
            val target = File(root, relative)
            ensureInside(root, target)

            when {
                entry.isDirectory -> target.mkdirs()
                entry is TarArchiveEntry && entry.isSymbolicLink -> {
                    target.parentFile?.mkdirs()
                    if (target.exists() || Files.isSymbolicLink(target.toPath())) target.delete()
                    Files.createSymbolicLink(target.toPath(), Paths.get(entry.linkName))
                    installed += relative
                }
                entry is TarArchiveEntry && entry.isLink -> {
                    // Hard link: copy the already extracted file.
                    val linked = pathMapper(normalize(entry.linkName))?.let { File(root, it) }
                    if (linked != null && linked.isFile) {
                        ensureInside(root, linked)
                        if (!linked.canonicalPath.startsWith(root.path + File.separator)) {
                            throw IOException("Archive hard link points outside the destination: ${entry.linkName}")
                        }
                        target.parentFile?.mkdirs()
                        replace(target, executable = linked.canExecute()) { out -> linked.inputStream().use { it.copyTo(out) } }
                        installed += relative
                    }
                }
                else -> {
                    target.parentFile?.mkdirs()
                    val mode = (entry as? TarArchiveEntry)?.mode ?: 0
                    replace(target, executable = mode and EXECUTE_BITS != 0) { archive.copyTo(it) }
                    installed += relative
                }
            }
        }
        return installed
    }

    /**
     * Writes a new file and renames it to [target]. A link with that name (a previous entry may
     * have planted one) is replaced, not followed: writing through it would land outside the
     * destination.
     */
    private fun replace(target: File, executable: Boolean, write: (OutputStream) -> Unit) {
        val temp = File(target.parentFile, ".nf-${System.nanoTime().toString(36)}.install").toPath()
        try {
            Files.newOutputStream(temp, StandardOpenOption.CREATE_NEW, StandardOpenOption.WRITE).use(write)
            if (executable) temp.toFile().setExecutable(true, false)
            Files.move(temp, target.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING)
        } finally {
            Files.deleteIfExists(temp)
        }
    }

    private fun normalize(path: String): String = path.removePrefix("./").trimStart('/')

    private fun ensureInside(root: File, target: File) {
        val canonicalParent = (target.parentFile ?: root).canonicalPath
        if (canonicalParent != root.path && !canonicalParent.startsWith(root.path + File.separator)) {
            throw IOException("Archive entry escapes destination: $target")
        }
    }

    /** Reports how far [input] was read; sits under the buffer, so [onRead] runs once per block. */
    private class CountingInputStream(input: InputStream, private val onRead: (Long) -> Unit) : FilterInputStream(input) {
        private var count = 0L

        override fun read(): Int = super.read().also { if (it >= 0) advance(1) }

        override fun read(buffer: ByteArray, offset: Int, length: Int): Int =
            super.read(buffer, offset, length).also { if (it > 0) advance(it.toLong()) }

        private fun advance(bytes: Long) {
            count += bytes
            onRead(count)
        }
    }

    private companion object {
        const val EXECUTE_BITS = 0b001_001_001
    }
}
