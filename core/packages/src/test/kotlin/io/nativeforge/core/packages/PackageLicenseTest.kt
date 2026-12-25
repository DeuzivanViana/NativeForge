package io.nativeforge.core.packages

import io.nativeforge.core.packages.install.PackageLicense
import io.nativeforge.core.packages.model.ArchiveFormat
import io.nativeforge.core.packages.model.InstallTarget
import io.nativeforge.core.packages.model.InstalledPackage
import io.nativeforge.core.packages.model.PackageInfo
import java.io.File
import java.nio.file.Files
import java.nio.file.Path
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class PackageLicenseTest {
    private val root: File = Files.createTempDirectory("nf-licenses").toFile()

    private fun installed(name: String, target: InstallTarget) = InstalledPackage(
        PackageInfo(name = name, version = "1.0", architecture = "aarch64", downloadUrl = "https://example.invalid", format = ArchiveFormat.DEB, target = target, sourceId = "test"),
        root.path, emptyList(), 0,
    )

    private fun write(path: String, text: String) = File(root, path).apply { parentFile.mkdirs(); writeText(text) }

    private fun link(path: String, target: String) {
        File(root, path).parentFile.mkdirs()
        Files.createSymbolicLink(File(root, path).toPath(), Path.of(target))
    }

    @Test
    fun `a bundled library's license files are read`() {
        write("share/licenses/sfml/license.md", "SFML")
        write("share/licenses/sfml/flac-COPYING.Xiph", "FLAC")
        write("include/x.h", "no")
        val license = PackageLicense.of(installed("sfml", InstallTarget.ISOLATED))
        assertEquals(mapOf("flac-COPYING.Xiph" to "FLAC", "license.md" to "SFML"), license.texts)
        assertFalse(license.isCopyleft)
    }

    @Test
    fun `a Termux package's link to a common license names it, installed or not`() {
        link("share/doc/readline/copyright", "../../LICENSES/GPL-3.0.txt")
        write("share/doc/readline/manual.html", "docs")
        val missing = PackageLicense.of(installed("readline", InstallTarget.PREFIX))
        assertEquals(listOf("GPL-3.0"), missing.names)
        assertEquals(emptyMap(), missing.texts)
        assertTrue(missing.isCopyleft)

        write("share/LICENSES/GPL-3.0.txt", "the text")
        assertEquals(mapOf("copyright" to "the text"), PackageLicense.of(installed("readline", InstallTarget.PREFIX)).texts)
    }

    @Test
    fun `a link that leaves the prefix is not read`() {
        val secret = Files.createTempFile("nf-secret", ".txt").toFile().apply { writeText("key") }
        link("share/doc/bad/copyright", secret.path)
        assertEquals(emptyMap(), PackageLicense.of(installed("bad", InstallTarget.PREFIX)).texts)
    }

    @Test
    fun `the GPL family is told apart from texts that only mention it`() {
        fun copyleft(text: String) = PackageLicense("p", "1", mapOf("COPYING" to text), emptyList()).isCopyleft
        assertTrue(copyleft("                    GNU GENERAL PUBLIC LICENSE\n                       Version 2, June 1991"))
        assertTrue(copyleft("GNU LESSER GENERAL PUBLIC LICENSE"))
        assertFalse(copyleft("compatible with the GNU General Public License"))
    }
}
