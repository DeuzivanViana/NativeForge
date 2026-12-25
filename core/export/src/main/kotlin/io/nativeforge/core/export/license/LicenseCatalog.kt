package io.nativeforge.core.export.license

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

/** What an export makes; some components are part of every export of one kind. */
@Serializable
enum class ExportKind {
    @SerialName("app") APP,
    @SerialName("web") WEB,
}

/** A group of the license list, in the order the list is shown. */
@Serializable
enum class ComponentGroup {
    @SerialName("app") APP,
    @SerialName("editor") EDITOR,
    @SerialName("web") WEB,
    @SerialName("library") LIBRARY,
    @SerialName("toolchain") TOOLCHAIN,
}

/** Somebody else's work inside NativeForge, or a library it bundles for programs. */
@Serializable
data class LicensedComponent(
    val group: ComponentGroup,
    val name: String,
    val version: String? = null,
    /** SPDX identifiers where they exist. */
    val license: String,
    val url: String,
    val description: String = "",
    /** Name of the bundled package, for libraries. */
    @SerialName("package") val packageName: String? = null,
    /** Exports that always contain this component. */
    val exports: List<ExportKind> = emptyList(),
    /** Its license can set terms for the whole program that uses it. */
    val copyleft: Boolean = false,
    /** File names of its license texts (see [LicenseCatalog.text]). */
    val texts: List<String> = emptyList(),
)

/**
 * The app's license list (`assets/legal/components.json`, checked by `tools/licenses.py`): shown
 * in Settings › About › Licenses and the source of the notices in exported programs.
 *
 * @param readText reads a file of `assets/legal/texts/`.
 */
class LicenseCatalog(val components: List<LicensedComponent>, private val readText: (String) -> String) {

    fun text(name: String): String = readText(name)

    /** The bundled library [packageName], or null for packages from other sources. */
    fun library(packageName: String): LicensedComponent? = components.firstOrNull { it.packageName == packageName }

    /** [component] as an entry of an export's notices. */
    fun notice(component: LicensedComponent) = LicenseNotice(
        name = component.name,
        version = component.version,
        license = component.license,
        url = component.url,
        texts = component.texts.map { LicenseText(it.substringAfterLast('/'), text(it)) },
    )

    /** What every export of this [kind] contains besides the program and its libraries. */
    fun runtimeNotices(kind: ExportKind): List<LicenseNotice> = components.filter { kind in it.exports }.map(::notice)

    companion object {
        // The list also has fields only tools/licenses.py reads.
        private val json = Json { ignoreUnknownKeys = true }

        fun parse(components: String, readText: (String) -> String) =
            LicenseCatalog(json.decodeFromString(ComponentList.serializer(), components).components, readText)
    }
}

@Serializable
private data class ComponentList(val components: List<LicensedComponent>)
