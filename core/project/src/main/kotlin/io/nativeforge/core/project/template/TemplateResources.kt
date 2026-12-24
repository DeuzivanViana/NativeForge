package io.nativeforge.core.project.template

import java.io.InputStream

/**
 * Template sources kept as plain files under `src/main/resources/io/nativeforge/core/project/templates/`,
 * so they can be compiled and tested like any C or C++ file. Larger examples live there;
 * short templates stay inline in [TemplateSources].
 */
internal object TemplateResources {
    private const val ROOT = "/io/nativeforge/core/project/templates/"

    /** Text of [path] (relative to the templates folder); fails loudly when the file is missing. */
    fun read(path: String): String = open(path).use { it.readBytes().toString(Charsets.UTF_8) }

    /** A file copied to the project as it is, byte by byte. */
    fun asset(path: String): TemplateAsset = TemplateAsset { open(path) }

    private fun open(path: String): InputStream =
        TemplateResources::class.java.getResourceAsStream(ROOT + path) ?: error("Template file $path is missing from the build")
}

/** A binary file of a template. It stays in the app until a project is created: listing templates does not read it. */
class TemplateAsset internal constructor(private val source: () -> InputStream) {
    fun open(): InputStream = source()
}
