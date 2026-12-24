package io.nativeforge.app.ui.remote

import android.Manifest
import android.annotation.SuppressLint
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.ContentCopy
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.LifecycleResumeEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.google.zxing.BarcodeFormat
import com.google.zxing.EncodeHintType
import com.google.zxing.qrcode.QRCodeWriter
import io.nativeforge.app.R
import io.nativeforge.app.di.appContainer
import io.nativeforge.app.remote.RemoteAccessSettings
import io.nativeforge.app.remote.RemoteAccessState
import io.nativeforge.app.remote.RemoteScreenActivity
import io.nativeforge.core.remote.security.AccessControl
import io.nativeforge.core.ui.component.CompactTopBar
import io.nativeforge.core.ui.component.FormSection
import io.nativeforge.core.ui.component.NfConfirmDialog
import io.nativeforge.core.ui.component.SegmentedChoice
import io.nativeforge.core.ui.component.SwitchRow
import io.nativeforge.core.ui.component.ToolbarIconButton
import io.nativeforge.core.ui.component.readableWidth
import java.text.DateFormat
import java.util.Date
import kotlinx.coroutines.delay

/**
 * Remote access: the phone serves the IDE to a browser on a computer on the same network.
 * Start/stop, the address and pairing code, the certificate fingerprint, trusted browsers,
 * the idle timeout and the battery setting that keeps it running with the screen off.
 */
@Composable
fun RemoteAccessScreen(onBack: () -> Unit) {
    val manager = appContainer().remoteAccess
    val state by manager.state.collectAsStateWithLifecycle()
    val settings by manager.settings.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val clipboard = LocalClipboardManager.current
    var batteryExempt by remember { mutableStateOf(manager.isIgnoringBatteryOptimizations) }
    var confirmRevokeAll by remember { mutableStateOf(false) }
    var confirmNewCertificate by remember { mutableStateOf(false) }

    // Addresses and the battery exemption can change while the screen is away (Wi-Fi, Settings).
    LifecycleResumeEffect(Unit) {
        manager.refresh()
        batteryExempt = manager.isIgnoringBatteryOptimizations
        onPauseOrDispose {}
    }

    val start = {
        manager.start()
        if (settings.blackScreen) context.startActivity(RemoteScreenActivity.intent(context))
    }
    // The server runs without it, but its notification, which can stop it, would not be seen.
    val notificationRequest = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { start() }

    Column(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background)) {
        CompactTopBar(
            title = stringResource(R.string.remote_title),
            subtitle = stringResource(R.string.remote_subtitle),
            navigation = { ToolbarIconButton(Icons.AutoMirrored.Filled.ArrowBack, stringResource(R.string.action_back), onBack) },
        )
        Column(
            Modifier
                .fillMaxSize()
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(12.dp)
                .readableWidth(),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            FormSection(stringResource(R.string.remote_section_server)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(
                            when {
                                state.running -> stringResource(R.string.remote_on)
                                state.starting -> stringResource(R.string.remote_starting)
                                else -> stringResource(R.string.remote_off)
                            },
                            style = MaterialTheme.typography.titleMedium,
                            color = if (state.running) MaterialTheme.colorScheme.tertiary else MaterialTheme.colorScheme.onSurface,
                        )
                        Text(
                            if (state.running) pluralStringResource(R.plurals.remote_browsers_connected, state.connectedBrowsers, state.connectedBrowsers)
                            else stringResource(R.string.remote_server_hint),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    Spacer(Modifier.width(8.dp))
                    if (state.running) {
                        OutlinedButton(onClick = manager::stop) { Text(stringResource(R.string.remote_stop)) }
                    } else {
                        Button(
                            onClick = {
                                if (needsNotificationPermission(context)) {
                                    notificationRequest.launch(Manifest.permission.POST_NOTIFICATIONS)
                                } else {
                                    start()
                                }
                            },
                            enabled = !state.starting,
                        ) { Text(stringResource(R.string.remote_start)) }
                    }
                }
                state.error?.let { Text(stringResource(R.string.remote_start_failed, it), color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall) }
            }

            if (state.running) {
                ConnectSection(state, onCopy = { clipboard.setText(AnnotatedString(it)) }, onNewCode = manager::newPairingCode)
            }

            FormSection(stringResource(R.string.remote_section_screen_off)) {
                SwitchRow(
                    stringResource(R.string.remote_black_screen),
                    settings.blackScreen,
                    { on -> manager.updateSettings { it.copy(blackScreen = on) } },
                    subtitle = stringResource(R.string.remote_black_screen_summary),
                )
                if (state.running) {
                    TextButton(onClick = { context.startActivity(RemoteScreenActivity.intent(context)) }) { Text(stringResource(R.string.remote_show_black_screen)) }
                }
                Text(
                    stringResource(R.string.remote_keep_awake_hint),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(stringResource(R.string.remote_battery), style = MaterialTheme.typography.bodyMedium)
                        Text(
                            if (batteryExempt) stringResource(R.string.remote_battery_exempt) else stringResource(R.string.remote_battery_restricted),
                            style = MaterialTheme.typography.bodySmall,
                            color = if (batteryExempt) MaterialTheme.colorScheme.tertiary else MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    if (!batteryExempt) {
                        TextButton(onClick = { requestBatteryExemption(context) }) { Text(stringResource(R.string.remote_allow)) }
                    }
                }
                Text(stringResource(R.string.remote_stop_when_idle), style = MaterialTheme.typography.bodyMedium)
                SegmentedChoice(
                    options = RemoteAccessSettings.IDLE_CHOICES,
                    selected = settings.idleMinutes,
                    onSelect = { minutes -> manager.updateSettings { it.copy(idleMinutes = minutes) } },
                    label = { if (it == 0) stringResource(R.string.remote_idle_never) else if (it < 60) stringResource(R.string.remote_idle_minutes, it) else stringResource(R.string.remote_idle_hours, it / 60) },
                    modifier = Modifier.fillMaxWidth(),
                )
                Text(
                    stringResource(R.string.remote_idle_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            FormSection(stringResource(R.string.remote_section_trusted)) {
                if (state.browsers.isEmpty()) {
                    Text(stringResource(R.string.remote_no_browsers), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                val format = remember { DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT) }
                state.browsers.forEach { browser ->
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(browser.label, style = MaterialTheme.typography.bodyMedium)
                            Text(
                                stringResource(R.string.remote_browser_dates, format.format(Date(browser.createdAtMillis)), format.format(Date(browser.lastSeenAtMillis))),
                                style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                        }
                        TextButton(onClick = { manager.revoke(browser) }) { Text(stringResource(R.string.remote_revoke), color = MaterialTheme.colorScheme.error) }
                    }
                }
                if (state.browsers.size > 1) {
                    TextButton(onClick = { confirmRevokeAll = true }) { Text(stringResource(R.string.remote_revoke_all), color = MaterialTheme.colorScheme.error) }
                }
                Text(
                    stringResource(R.string.remote_trusted_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }

            FormSection(stringResource(R.string.remote_section_security)) {
                Text(
                    stringResource(R.string.remote_security_notes),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                TextButton(onClick = { confirmNewCertificate = true }, enabled = !state.running) { Text(stringResource(R.string.remote_new_certificate_button)) }
            }
        }
    }

    if (confirmRevokeAll) {
        NfConfirmDialog(
            title = stringResource(R.string.remote_revoke_all_title),
            message = stringResource(R.string.remote_revoke_all_message),
            confirmLabel = stringResource(R.string.remote_revoke_all),
            onConfirm = { confirmRevokeAll = false; manager.revokeAll() },
            onDismiss = { confirmRevokeAll = false },
            destructive = true,
        )
    }
    if (confirmNewCertificate) {
        NfConfirmDialog(
            title = stringResource(R.string.remote_new_certificate_title),
            message = stringResource(R.string.remote_new_certificate_message),
            confirmLabel = stringResource(R.string.remote_make_new),
            onConfirm = { confirmNewCertificate = false; manager.resetCertificate() },
            onDismiss = { confirmNewCertificate = false },
        )
    }
}

@Composable
private fun ConnectSection(state: RemoteAccessState, onCopy: (String) -> Unit, onNewCode: () -> Unit) {
    FormSection(stringResource(R.string.remote_section_connect)) {
        val url = state.primaryUrl
        if (url == null) {
            Text(
                stringResource(R.string.remote_no_network),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.error,
            )
            return@FormSection
        }
        Text(stringResource(R.string.remote_step_open), style = MaterialTheme.typography.bodyMedium)
        state.addresses.forEachIndexed { index, address ->
            val full = "https://${RemoteAccessState.hostPart(address)}:${state.port}"
            Row(verticalAlignment = Alignment.CenterVertically) {
                SelectionContainer(Modifier.weight(1f)) {
                    Text(
                        full,
                        fontFamily = FontFamily.Monospace,
                        fontSize = if (index == 0) 16.sp else 13.sp,
                        fontWeight = if (index == 0) FontWeight.Medium else FontWeight.Normal,
                        color = if (index == 0) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                ToolbarIconButton(Icons.Filled.ContentCopy, stringResource(R.string.remote_copy_address), { onCopy(full) })
            }
        }
        Text(stringResource(R.string.remote_step_certificate), style = MaterialTheme.typography.bodyMedium)
        SelectionContainer {
            Text(
                state.fingerprint.split(':').take(8).joinToString(":"),
                fontFamily = FontFamily.Monospace,
                fontSize = 13.sp,
                color = MaterialTheme.colorScheme.secondary,
            )
        }
        Text(stringResource(R.string.remote_step_continue), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Text(stringResource(R.string.remote_step_code), style = MaterialTheme.typography.bodyMedium)
        val code = state.pairingCode
        var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
        LaunchedEffect(code) {
            while (code != null) {
                now = System.currentTimeMillis()
                delay(1000)
            }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (code != null && code.expiresAtMillis > now) {
                Column(Modifier.weight(1f)) {
                    Text(
                        AccessControl.formatCode(code.code),
                        fontFamily = FontFamily.Monospace,
                        fontSize = 28.sp,
                        fontWeight = FontWeight.SemiBold,
                        letterSpacing = 3.sp,
                    )
                    val left = (code.expiresAtMillis - now) / 1000
                    Text(
                        stringResource(R.string.remote_code_expires, left / 60, left % 60),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                ToolbarIconButton(Icons.Filled.Refresh, stringResource(R.string.remote_new_code), onNewCode)
            } else {
                Button(onClick = onNewCode) { Text(stringResource(R.string.remote_show_code)) }
            }
        }
        if (code != null && code.expiresAtMillis > now) {
            Text(
                stringResource(R.string.remote_scan_hint),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                QrCode("$url/#pair=${code.code}", Modifier.size(180.dp))
            }
        }
    }
}

/** A QR code drawn with ZXing (black on white, as scanners expect). */
@Composable
private fun QrCode(text: String, modifier: Modifier = Modifier) {
    val bitmap = remember(text) {
        val matrix = QRCodeWriter().encode(text, BarcodeFormat.QR_CODE, 0, 0, mapOf(EncodeHintType.MARGIN to 2))
        val pixels = IntArray(matrix.width * matrix.height) { i ->
            if (matrix.get(i % matrix.width, i / matrix.width)) android.graphics.Color.BLACK else android.graphics.Color.WHITE
        }
        Bitmap.createBitmap(pixels, matrix.width, matrix.height, Bitmap.Config.ARGB_8888).asImageBitmap()
    }
    Box(modifier.clip(RoundedCornerShape(8.dp))) {
        Image(bitmap, contentDescription = stringResource(R.string.remote_qr_description), modifier = Modifier.fillMaxSize(), filterQuality = FilterQuality.None)
    }
}

@SuppressLint("BatteryLife") // F-Droid build; the user asks for it explicitly with the "Allow" button.
private fun requestBatteryExemption(context: android.content.Context) {
    val direct = Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:${context.packageName}"))
    try {
        context.startActivity(direct)
    } catch (e: ActivityNotFoundException) {
        runCatching { context.startActivity(Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)) }
    }
}

/** Android 13 and newer ask for it themselves only for apps that target an older API. */
private fun needsNotificationPermission(context: Context): Boolean =
    minOf(Build.VERSION.SDK_INT, context.applicationInfo.targetSdkVersion) >= Build.VERSION_CODES.TIRAMISU &&
        context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
