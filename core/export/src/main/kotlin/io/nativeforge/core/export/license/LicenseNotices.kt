package io.nativeforge.core.export.license

/** The license of one library in an exported program. */
data class LicenseNotice(
    val name: String,
    val version: String?,
    /** Short name, or null when only the texts tell. */
    val license: String?,
    val url: String?,
    val texts: List<LicenseText>,
)

data class LicenseText(val fileName: String, val content: String)

/**
 * Writes the file with the copyright notices of an exported program's libraries. Most licenses,
 * also the permissive ones (MIT, BSD, Apache), ask that their notice comes with the program.
 */
object LicenseNotices {
    /** Name of the file in an app's assets and in a web export's folder. */
    const val FILE_NAME = "THIRD_PARTY_LICENSES.txt"

    fun write(program: String, notices: List<LicenseNotice>): String = buildString {
        appendLine("$program contains the third-party software listed here, each under its own license.")
        appendLine("These notices do not cover $program itself, whose license its author chooses.")
        appendLine()
        notices.forEach { notice ->
            append("* ").append(notice.name)
            notice.version?.takeIf { it.isNotBlank() }?.let { append(' ').append(it) }
            appendLine()
            notice.license?.let { appendLine("  License: $it") }
            notice.url?.let { appendLine("  $it") }
            if (notice.texts.isEmpty()) appendLine("  The package has no license file; see the project's page.")
        }
        // Many libraries share one text (Apache-2.0, zlib with the same authors): write it once.
        val users = LinkedHashMap<String, MutableList<String>>()
        notices.forEach { notice ->
            notice.texts.forEach { text -> users.getOrPut(text.content.trim()) { mutableListOf() }.let { if (notice.name !in it) it += notice.name } }
        }
        users.forEach { (text, names) ->
            appendLine()
            appendLine(RULE)
            appendLine(names.joinToString())
            appendLine(RULE)
            appendLine()
            appendLine(text)
        }
    }

    private val RULE = "=".repeat(72)
}
