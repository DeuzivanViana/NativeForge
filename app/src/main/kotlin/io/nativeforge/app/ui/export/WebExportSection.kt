package io.nativeforge.app.ui.export

import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.util.Log
import android.webkit.ConsoleMessage
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Close
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.core.content.FileProvider
import io.nativeforge.core.ui.component.CompactButtonPadding
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.DialogPrimaryButton
import io.nativeforge.core.ui.component.DialogSecondaryButton
import io.nativeforge.core.ui.component.FormSection
import io.nativeforge.core.ui.component.NfDialog
import io.nativeforge.core.ui.component.ToolbarIconButton
import java.io.ByteArrayInputStream
import java.io.File

internal const val WEB_CONSOLE_ONLY = "Only console programs can be exported for the web. Graphical programs (SDL, raylib, " +
    "OpenGL ES) would need Emscripten, which does not run on Android."

internal const val WEB_MISSING_LIBRARY = "These functions come from a compiled library, and the libraries NativeForge installs " +
    "are built for Android only. A web build can use the C and C++ standard libraries, header-only libraries " +
    "(glm, nlohmann-json, stb...) and ncurses, which NativeForge provides for the web page's terminal."

/** What a web export holds, shown when "Web page" is the export target. */
@Composable
internal fun WebTargetInfo(consoleProgram: Boolean) {
    FormSection("Web page (WebAssembly)") {
        Text(
            "Runs the program in any browser: a page with a terminal (index.html) and the .wasm module, in a zip. " +
                "Every C/C++ file in the source folder is compiled with clang for WASI. Full-screen ncurses programs " +
                "work: the page shows their screen and sends keys, taps and rotations. Open index.html from the zip, " +
                "or put the folder on any static web host.",
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        if (!consoleProgram) {
            Text(WEB_CONSOLE_ONLY, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.error)
        }
    }
}

/** Progress, errors and the finished page's actions, in the export screen's bottom panel. */
@Composable
internal fun WebResult(state: ExportUiState, onPreview: () -> Unit, onSave: (File) -> Unit) {
    val context = LocalContext.current
    when (val status = state.webStatus) {
        is ExportStatus.Working -> ExportProgress(status.step)
        is ExportStatus.Failed -> ExportError(status.message)
        is ExportStatus.Done -> {
            ResultSummary("Web page ready", status.apk)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                if (state.webPage != null) WebButton("Preview", filled = true, onClick = onPreview)
                WebButton("Save zip to…") { onSave(status.apk) }
                WebButton("Share") { shareZip(context, status.apk) }
            }
        }
        ExportStatus.Idle -> Unit
    }
}

@Composable
private fun WebButton(text: String, filled: Boolean = false, onClick: () -> Unit) {
    val content: @Composable androidx.compose.foundation.layout.RowScope.() -> Unit = {
        Text(text, style = MaterialTheme.typography.labelLarge, maxLines = 1, softWrap = false)
    }
    if (filled) {
        Button(onClick = onClick, shape = MaterialTheme.shapes.small, contentPadding = CompactButtonPadding, modifier = Modifier.height(32.dp), content = content)
    } else {
        OutlinedButton(onClick = onClick, shape = MaterialTheme.shapes.small, contentPadding = CompactButtonPadding, modifier = Modifier.height(32.dp), content = content)
    }
}

private fun shareZip(context: Context, zip: File) {
    val uri = FileProvider.getUriForFile(context, "${context.packageName}.files", zip)
    val intent = Intent(Intent.ACTION_SEND)
        .setType("application/zip")
        .putExtra(Intent.EXTRA_STREAM, uri)
        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    context.startActivity(Intent.createChooser(intent, "Share ${zip.name}"))
}

/** Asks before downloading Termux's wasi-libc, like the toolchain's own consent dialog. */
@Composable
internal fun WebDownloadDialog(prompt: WebDownloadPrompt, onAccept: () -> Unit, onDecline: () -> Unit) {
    val size = prompt.sizeBytes?.let { " (about %.0f MB)".format(it / 1_048_576.0) }.orEmpty()
    NfDialog(
        title = "Download the WebAssembly libraries?",
        onDismiss = onDecline,
        maxWidth = 480.dp,
        actions = {
            DialogSecondaryButton("Not now", onDecline)
            DialogPrimaryButton("Download", onAccept)
        },
    ) {
        Text(
            "Building for the web needs wasi-libc$size: the C and C++ standard libraries for WebAssembly (WASI). " +
                "NativeForge downloads it once from the Termux package repository (packages-cf.termux.dev, or packages.termux.dev when it fails) and uses it " +
                "with the clang you already have.\n\nLike the compiler, it is free software that is not built or checked " +
                "by F-Droid or by the store you installed NativeForge from.",
            style = MaterialTheme.typography.bodySmall,
            modifier = Modifier.padding(14.dp),
        )
    }
}

/** A reserved host for app content (androidx.webkit uses it too); it never reaches the network. */
private const val PREVIEW_URL = "https://appassets.androidplatform.net/nativeforge-preview/index.html"

/**
 * Runs the exported page in a WebView. The page is served from a fixed https address that
 * the WebView client answers itself, so it gets a real (secure) origin like a page on a web
 * host, without file, content or network access: every other request gets a 404, links
 * don't navigate, and the page's own CSP allows only its inline script and module.
 * Script errors are shown under the page, since a WebView has no console to look at.
 */
@SuppressLint("SetJavaScriptEnabled")
@Composable
internal fun WebPreviewDialog(page: File, title: String, onDismiss: () -> Unit) {
    var error by remember { mutableStateOf<String?>(null) }
    val webView = remember { WebView.getCurrentWebViewPackage()?.versionName?.substringBefore('.')?.toIntOrNull() }
    Dialog(onDismissRequest = onDismiss, properties = DialogProperties(usePlatformDefaultWidth = false)) {
        Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding().imePadding()) {
            CompactTopBar(
                title = "Web preview",
                subtitle = title,
                navigation = { ToolbarIconButton(Icons.Filled.Close, "Close", onDismiss) },
            )
            if (webView != null && webView < JSPI_CHROME_VERSION) {
                PreviewNote(
                    "This WebView (Chrome $webView) has no JavaScript Promise Integration, so input is asked in a dialog " +
                        "and full-screen programs can't read keys. Update \"Android System WebView\", or open the zip's " +
                        "index.html in Chrome.",
                    MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            AndroidView(
                factory = { context -> previewWebView(context, page) { message -> error = message } },
                onRelease = { it.destroy() },
                modifier = Modifier.fillMaxWidth().weight(1f),
            )
            error?.let { PreviewNote(it, MaterialTheme.colorScheme.error) }
        }
    }
}

/** WebAssembly JSPI (WebAssembly.Suspending) shipped in Chrome 137. */
private const val JSPI_CHROME_VERSION = 137

@Composable
private fun PreviewNote(text: String, color: Color) {
    SelectionContainer {
        Text(
            text,
            color = color,
            style = MaterialTheme.typography.labelSmall,
            fontFamily = FontFamily.Monospace,
            modifier = Modifier.fillMaxWidth().background(MaterialTheme.colorScheme.surfaceVariant).padding(horizontal = 12.dp, vertical = 6.dp),
        )
    }
}

@SuppressLint("SetJavaScriptEnabled")
private fun previewWebView(context: Context, page: File, onError: (String) -> Unit): WebView = WebView(context).apply {
    settings.javaScriptEnabled = true
    settings.allowFileAccess = false
    settings.allowContentAccess = false
    settings.blockNetworkLoads = true
    settings.domStorageEnabled = false
    settings.setGeolocationEnabled(false)
    settings.cacheMode = WebSettings.LOAD_NO_CACHE
    setBackgroundColor(android.graphics.Color.rgb(0x16, 0x18, 0x1d))
    webChromeClient = object : WebChromeClient() {
        // The default client also shows the page's prompt() dialogs (input without JSPI).
        override fun onConsoleMessage(message: ConsoleMessage): Boolean {
            if (message.messageLevel() == ConsoleMessage.MessageLevel.ERROR) {
                onError("${message.message()} (line ${message.lineNumber()})")
            }
            Log.d("NativeForge", "web preview: ${message.message()}")
            return true
        }
    }
    webViewClient = object : WebViewClient() {
        override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest) = true

        override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse {
            if (request.url.toString() != PREVIEW_URL) return notFound()
            val stream = runCatching { page.inputStream() }.getOrElse {
                onErrorOnMain(view, onError, "Can't read ${page.path}: ${it.message}")
                return notFound()
            }
            return WebResourceResponse("text/html", "utf-8", 200, "OK", mapOf("Cache-Control" to "no-store"), stream)
        }

        override fun onReceivedError(view: WebView, request: WebResourceRequest, error: WebResourceError) {
            if (request.isForMainFrame) onError("The page did not load: ${error.description}")
        }
    }
    loadUrl(PREVIEW_URL)
}

private fun notFound() = WebResourceResponse("text/plain", "utf-8", 404, "Not Found", emptyMap(), ByteArrayInputStream(ByteArray(0)))

private fun onErrorOnMain(view: WebView, onError: (String) -> Unit, message: String) {
    view.post { onError(message) }
}
