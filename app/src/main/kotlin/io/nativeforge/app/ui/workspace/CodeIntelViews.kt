package io.nativeforge.app.ui.workspace

import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.nativeforge.app.R
import io.nativeforge.core.lsp.SignatureHelp
import io.nativeforge.core.project.search.FileMatches
import io.nativeforge.core.project.search.SearchMatch
import io.nativeforge.core.ui.component.NfDialog
import kotlinx.coroutines.flow.StateFlow
import java.io.File

/** One row of the references list: a file header or a reference inside it. */
private sealed interface ReferenceRow {
    data class Header(val file: FileMatches) : ReferenceRow
    data class Hit(val file: File, val match: SearchMatch) : ReferenceRow
}

/** Shift+F12: every place a symbol is used, grouped by file; a tap opens the file there. */
@Composable
fun ReferencesDialog(
    references: ReferencesView,
    onOpen: (File, SearchMatch) -> Unit,
    onDismiss: () -> Unit,
) {
    val list = references.list
    val rows = remember(list) {
        list.files.flatMap { file -> listOf<ReferenceRow>(ReferenceRow.Header(file)) + file.matches.map { ReferenceRow.Hit(file.file, it) } }
    }
    val summary = stringResource(
        R.string.search_results_summary,
        pluralStringResource(R.plurals.search_result_count, list.totalMatches, list.totalMatches),
        pluralStringResource(R.plurals.common_file_count, list.files.size, list.files.size),
    )
    NfDialog(
        title = stringResource(R.string.references_title, references.symbol.ifEmpty { "?" }),
        subtitle = summary,
        onDismiss = onDismiss,
        maxWidth = 720.dp,
    ) {
        LazyColumn(Modifier.fillMaxWidth().heightIn(max = 480.dp)) {
            items(rows, contentType = { if (it is ReferenceRow.Header) "header" else "hit" }) { row ->
                when (row) {
                    is ReferenceRow.Header -> FileHeader(row.file)
                    is ReferenceRow.Hit -> MatchRow(row.match) { onOpen(row.file, row.match) }
                }
            }
        }
        if (list.outside > 0) {
            Text(
                stringResource(R.string.references_outside, list.outside),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 6.dp),
            )
        }
    }
}

/**
 * Parameter hints above the editing toolbar: the signature of the call around the caret with
 * the current parameter in bold, the overload shown when there are several, and the first line
 * of its documentation. Collects [help] itself, so typing only recomposes this bar. A tap closes it.
 */
@Composable
fun ParameterHintsBar(help: StateFlow<SignatureHelp?>, onDismiss: () -> Unit) {
    val current by help.collectAsStateWithLifecycle()
    val shown = current ?: return
    val signature = shown.active ?: return
    val accent = MaterialTheme.colorScheme.primary
    val label = remember(shown, accent) {
        val range = shown.activeParameterRange()
        buildAnnotatedString {
            if (range == null) {
                append(signature.label)
            } else {
                append(signature.label.substring(0, range.first))
                withStyle(SpanStyle(color = accent, fontWeight = FontWeight.Bold, textDecoration = TextDecoration.Underline)) {
                    append(signature.label.substring(range.first, range.last + 1))
                }
                append(signature.label.substring(range.last + 1))
            }
        }
    }
    Surface(color = MaterialTheme.colorScheme.surfaceContainerHigh, modifier = Modifier.fillMaxWidth()) {
        Column {
            HorizontalDivider(color = MaterialTheme.colorScheme.outlineVariant)
            Row(
                Modifier.fillMaxWidth().clickable(onClickLabel = stringResource(R.string.parameter_hints_close), onClick = onDismiss)
                    .padding(start = 10.dp, end = 4.dp, top = 4.dp, bottom = 4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.weight(1f)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        if (shown.signatures.size > 1) {
                            val index = shown.signatures.indexOf(signature) + 1
                            Text(
                                stringResource(R.string.parameter_hints_overloads, index, shown.signatures.size),
                                style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                                modifier = Modifier.padding(end = 8.dp),
                            )
                        }
                        Text(
                            label,
                            style = MaterialTheme.typography.bodySmall,
                            fontFamily = FontFamily.Monospace,
                            maxLines = 1,
                            softWrap = false,
                            modifier = Modifier.horizontalScroll(rememberScrollState()),
                        )
                    }
                    signature.documentation?.lineSequence()?.firstOrNull { it.isNotBlank() }?.let { doc ->
                        Text(
                            doc.trim(),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                    }
                }
                Icon(
                    Icons.Filled.Close,
                    contentDescription = stringResource(R.string.parameter_hints_close),
                    tint = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(6.dp),
                )
            }
        }
    }
}
