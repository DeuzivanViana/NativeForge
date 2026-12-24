package io.nativeforge.core.build

/**
 * Compiler flags of a project the user has not trusted yet that clangd may still get.
 *
 * clangd parses files as soon as a project opens, before any confirmation, and some clang flags
 * write wherever they are told even then: `-MJ <file>` and `-Xclang -diagnostic-log-file` append
 * to any file the IDE can write, `-fmodules-cache-path=` creates folders, and `@file` reads more
 * flags from a file. So this is a list of what is known to be harmless, not of what is dangerous.
 */
object EditorFlags {
    /** Take their value attached or as the next argument. */
    private val WITH_VALUE = listOf("-D", "-U", "-I")
    private const val SYSTEM_INCLUDE = "-isystem"

    /** Warnings, but not `-Wp,`, `-Wl,` and `-Wa,`, which pass arguments to other tools. */
    private val WARNING = Regex("-W[A-Za-z0-9+=-]*")
    private val STANDARD = Regex("-std=[a-z0-9+:]+")

    private val PLAIN = setOf(
        "-w", "-pedantic", "-pedantic-errors", "-ansi", "-pthread",
        "-fexceptions", "-fno-exceptions", "-frtti", "-fno-rtti", "-fsigned-char", "-funsigned-char",
        "-fms-extensions", "-fblocks", "-fpermissive", "-ffreestanding", "-fno-builtin", "-fopenmp",
        "-fshort-enums", "-fno-strict-aliasing", "-fwrapv", "-fchar8_t", "-fno-char8_t",
    )

    /** The flags of [flags] that only change how sources are read, in order. */
    fun safe(flags: List<String>): List<String> = buildList {
        var i = 0
        while (i < flags.size) {
            val flag = flags[i++]
            if (flag in WITH_VALUE || flag == SYSTEM_INCLUDE) {
                // A value starting with '@' would be expanded as a file of flags, one with '-' may be a flag.
                val value = flags.getOrNull(i)?.takeUnless { it.isEmpty() || it[0] == '@' || it[0] == '-' } ?: continue
                add(flag)
                add(value)
                i++
            } else if (flag in PLAIN || WITH_VALUE.any(flag::startsWith) || WARNING.matches(flag) || STANDARD.matches(flag)) {
                add(flag)
            }
        }
    }
}
