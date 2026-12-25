package io.nativeforge.app.ui.legal

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.nativeforge.app.R
import io.nativeforge.app.di.appContainer
import io.nativeforge.core.export.license.ComponentGroup
import io.nativeforge.core.export.license.LicenseCatalog
import io.nativeforge.core.export.license.LicenseParagraphs
import io.nativeforge.core.export.license.LicensedComponent
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.DenseRow
import io.nativeforge.core.ui.component.SectionHeader
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.component.readableWidth
import kotlinx.coroutines.withContext

/** The app's own license, then every component's (`assets/legal`, no network needed). */
@Composable
fun LicensesScreen(onBack: () -> Unit, onOpenAppLicense: () -> Unit, onOpenComponent: (name: String) -> Unit) {
    val catalog = licenseCatalog()
    LegalPage(stringResource(R.string.legal_licenses), stringResource(R.string.legal_licenses_subtitle), onBack) {
        // Composed once there is something to show: an empty list would drop the position to come back to.
        if (catalog != null) LazyColumn(Modifier.fillMaxSize().navigationBarsPadding(), contentPadding = PaddingValues(vertical = 8.dp)) {
            item {
                DenseRow(
                    title = stringResource(R.string.legal_app_license),
                    subtitle = stringResource(R.string.legal_app_license_summary),
                    onClick = onOpenAppLicense,
                    modifier = Modifier.readableWidth(),
                )
            }
            ComponentGroup.entries.forEach { group ->
                val components = catalog.components.filter { it.group == group }
                if (components.isEmpty()) return@forEach
                item(key = group.name) { SectionHeader(stringResource(group.title()), Modifier.readableWidth()) }
                items(components, key = { it.name }) { component ->
                    DenseRow(
                        title = component.title(),
                        subtitle = component.license,
                        onClick = { onOpenComponent(component.name) },
                        modifier = Modifier.readableWidth(),
                    )
                }
            }
        }
    }
}

/** NativeForge's copyright, the absence of a warranty, the additional permission and the GPL. */
@Composable
fun AppLicenseScreen(onBack: () -> Unit) {
    val catalog = licenseCatalog()
    val notice = stringResource(R.string.legal_app_notice)
    val paragraphs = readParagraphs(catalog) { listOf(notice) + LicenseParagraphs.of(it.text("nativeforge-exception.txt")) + LicenseParagraphs.of(it.text("gpl-3.0.txt")) }
    LegalPage(stringResource(R.string.legal_app_license), stringResource(R.string.legal_app_license_summary), onBack) {
        LegalText(paragraphs) { ProjectLink(SOURCE_CODE_URL) }
    }
}

/** What a component is, its page and its license texts. */
@Composable
fun ComponentLicenseScreen(name: String, onBack: () -> Unit) {
    val catalog = licenseCatalog()
    val component = catalog?.components?.firstOrNull { it.name == name }
    val paragraphs = readParagraphs(catalog) { list ->
        component?.let { found -> listOfNotNull(found.description.ifEmpty { null }) + found.texts.flatMap { LicenseParagraphs.of(list.text(it)) } }.orEmpty()
    }
    LegalPage(component?.title() ?: name, component?.license.orEmpty(), onBack) {
        LegalText(paragraphs) { component?.let { ProjectLink(it.url) } }
    }
}

@Composable
fun PrivacyScreen(onBack: () -> Unit) {
    val container = appContainer()
    val paragraphs by produceState(emptyList<String>()) {
        value = withContext(container.dispatchers.io) { LicenseParagraphs.of(container.legalText("privacy.md")) }
    }
    LegalPage(stringResource(R.string.legal_privacy), stringResource(R.string.legal_privacy_summary), onBack) {
        // The screen's title is the text's own first heading.
        LegalText(paragraphs.drop(1), monospace = false) { ProjectLink(LEGAL_PAGE_URL) }
    }
}

@Composable
private fun LegalPage(title: String, subtitle: String, onBack: () -> Unit, content: @Composable () -> Unit) {
    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)) {
        CompactTopBar(
            title = title,
            subtitle = subtitle,
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
        )
        content()
    }
}

/**
 * One list item per paragraph: the GPL alone is 35 KB, too much to lay out as one text.
 */
@Composable
private fun LegalText(paragraphs: List<String>, monospace: Boolean = true, header: @Composable () -> Unit) {
    // As in the license list: an empty list would drop the saved position.
    if (paragraphs.isNotEmpty()) SelectionContainer {
        LazyColumn(Modifier.fillMaxSize().navigationBarsPadding(), contentPadding = PaddingValues(horizontal = 16.dp, vertical = 12.dp)) {
            item { Row(Modifier.readableWidth()) { header() } }
            items(paragraphs) { paragraph ->
                val heading = !monospace && paragraph.startsWith("#")
                Text(
                    if (heading) paragraph.trimStart('#', ' ') else paragraph,
                    style = if (heading) MaterialTheme.typography.titleSmall else MaterialTheme.typography.bodySmall,
                    fontFamily = if (monospace) FontFamily.Monospace else null,
                    fontSize = if (monospace) 11.sp else MaterialTheme.typography.bodyMedium.fontSize,
                    color = MaterialTheme.colorScheme.onBackground,
                    modifier = Modifier.readableWidth().padding(bottom = 10.dp),
                )
            }
        }
    }
}

@Composable
private fun ProjectLink(url: String) {
    val links = LocalUriHandler.current
    // A phone without a browser throws; the address stays readable on the button.
    TextButton(onClick = { runCatching { links.openUri(url) } }, contentPadding = PaddingValues(0.dp)) {
        Text(url, style = MaterialTheme.typography.bodySmall)
    }
}

/** Null until it is read from the assets, off the main thread. */
@Composable
private fun licenseCatalog(): LicenseCatalog? {
    val container = appContainer()
    val catalog by produceState<LicenseCatalog?>(null) { value = withContext(container.dispatchers.io) { container.licenseCatalog } }
    return catalog
}

/** The texts come from the assets too: read off the main thread, empty until then. */
@Composable
private fun readParagraphs(catalog: LicenseCatalog?, read: (LicenseCatalog) -> List<String>): List<String> {
    val container = appContainer()
    val paragraphs by produceState(emptyList<String>(), catalog) {
        value = catalog?.let { withContext(container.dispatchers.io) { read(it) } }.orEmpty()
    }
    return paragraphs
}

private fun LicensedComponent.title() = listOfNotNull(name, version).joinToString(" ")

private fun ComponentGroup.title(): Int = when (this) {
    ComponentGroup.APP -> R.string.legal_group_app
    ComponentGroup.EDITOR -> R.string.legal_group_editor
    ComponentGroup.WEB -> R.string.legal_group_web
    ComponentGroup.LIBRARY -> R.string.legal_group_library
    ComponentGroup.TOOLCHAIN -> R.string.legal_group_toolchain
}

const val SOURCE_CODE_URL = "https://github.com/DeuzivanViana/NativeForge"

/** The same licenses and privacy text on the web, also in Portuguese (`site/`). */
private const val LEGAL_PAGE_URL = "https://deuzivanviana.github.io/NativeForge/"
