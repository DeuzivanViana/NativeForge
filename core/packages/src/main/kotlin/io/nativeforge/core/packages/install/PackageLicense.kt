package io.nativeforge.core.packages.install

import io.nativeforge.core.common.SafeFiles
import io.nativeforge.core.common.io.readAtMost
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.InstalledPackage
import java.io.File
import java.nio.file.Files

/**
 * The license files of an installed package.
 *
 * @param texts contents by file name.
 * @param names licenses the package only names: Termux links the common ones (`GPL-3.0`) to a
 *   shared folder that belongs to another package, which may not be installed.
 */
data class PackageLicense(val name: String, val version: String, val texts: Map<String, String>, val names: List<String>) {

    /**
     * True for the GPL family, whose terms can extend to a program that contains the package.
     * Looks for the licenses' own titles, so a text that only mentions the GPL does not count.
     */
    val isCopyleft: Boolean
        get() = names.any { COPYLEFT_NAME.containsMatchIn(it) } || texts.values.any { COPYLEFT_TITLE.containsMatchIn(it) }

    companion object {
        private val COPYLEFT_NAME = Regex("^[AL]?GPL", RegexOption.IGNORE_CASE)
        private val COPYLEFT_TITLE = Regex("GNU (?:(?:LESSER|LIBRARY|AFFERO) )?GENERAL PUBLIC LICENSE")
        private val LICENSE_FILE = Regex("^(?:copying|copyright|licen[cs]e|notice)", RegexOption.IGNORE_CASE)
        private const val MAX_BYTES = 1 shl 20

        /** Bundled libraries keep them in `share/licenses/`, Termux packages in `share/doc/<name>/`. */
        fun of(pkg: InstalledPackage): PackageLicense {
            val root = File(pkg.root)
            val texts = sortedMapOf<String, String>()
            val names = mutableListOf<String>()
            fun read(file: File) {
                texts[file.name] = file.inputStream().use { it.readAtMost(MAX_BYTES) }.decodeToString()
            }
            if (pkg.info.target == InstallTarget.ISOLATED) {
                SafeFiles.regularFiles(File(root, "share/licenses")).forEach(::read)
            } else {
                val folder = "share/doc/${pkg.info.name}"
                File(root, folder).list().orEmpty().sorted().filter { LICENSE_FILE.containsMatchIn(it) }.forEach { name ->
                    val file = File(root, "$folder/$name")
                    if (SafeFiles.isSymlink(file)) names += Files.readSymbolicLink(file.toPath()).fileName.toString().removeSuffix(".txt")
                    // Null for a link that leaves the prefix.
                    SafeFiles.resolveInside(root, "$folder/$name")?.takeIf { it.isFile }?.let(::read)
                }
            }
            return PackageLicense(pkg.info.name, pkg.info.version, texts, names)
        }
    }
}
