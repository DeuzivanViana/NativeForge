package io.nativeforge.feature.runner

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattService
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.ActivityNotFoundException
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.location.LocationManager
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.util.Log
import java.util.IdentityHashMap
import java.util.UUID
import java.util.concurrent.ConcurrentLinkedQueue

/**
 * Bluetooth scanning for native programs, called through JNI.
 *
 * Android reports nearby devices to Java callbacks ([ScanCallback] for Bluetooth Low Energy, a
 * broadcast for Classic discovery, [BluetoothGattCallback] for a connection), and C or C++ code
 * cannot implement a Java interface or a receiver by itself. This object is those callbacks:
 * a program calls [start], then takes Android's own objects from [pollLe] (a [ScanResult]) and
 * [pollClassic] (the `ACTION_FOUND` [Intent]) and reads them with the regular `android.bluetooth`
 * classes. [inspect] connects to one device and lists its GATT services as text.
 *
 * Permissions: the IDE targets API 28, so it uses the legacy `BLUETOOTH` / `BLUETOOTH_ADMIN`
 * permissions plus location, which [requestPermissions] asks for. Exported apps target
 * API 36 unless the user picks another: from API 31 on, Android 12 and newer also need `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT`, which the
 * Bluetooth export permission declares. Scan results also need location (permission and the
 * system switch) because the manifest does not claim `neverForLocation`.
 *
 * It works in every host (NativeActivity, SDL3, SDL2) and in exported apps. Native code finds
 * this class through the activity's class loader, like [NfcReader]; the methods are static for
 * JNI, and their names and signatures are part of what programs rely on: keep them.
 *
 * Android blocks an app that starts more than five scans in 30 seconds without telling it
 * (no results arrive): programs should not call [start] in a loop.
 */
@SuppressLint("MissingPermission") // Every call is guarded by status() and SecurityException handlers.
object BluetoothScanner {

    /** The phone has no Bluetooth. */
    const val UNSUPPORTED = 0

    /** Bluetooth is turned off. */
    const val OFF = 1

    /** A permission is missing: call [requestPermissions], or [openSettings] with [SETTINGS_APP]. */
    const val NO_PERMISSION = 2

    /** Location is turned off in the system settings: Android hides scan results until it is on. */
    const val LOCATION_OFF = 3

    /** Everything is in place; [start] can scan. */
    const val READY = 4

    /** [start] mode bit: Bluetooth Low Energy advertisements. */
    const val MODE_LE = 1

    /** [start] mode bit: Classic (BR/EDR) inquiry, which finds discoverable phones, headsets, cars, computers. */
    const val MODE_CLASSIC = 2

    /** [openSettings]: turn Bluetooth on. */
    const val SETTINGS_BLUETOOTH = 0

    /** [openSettings]: the system location switch. */
    const val SETTINGS_LOCATION = 1

    /** [openSettings]: this app's page, for permissions refused with "Don't ask again". */
    const val SETTINGS_APP = 2

    private const val TAG = "NativeForgeBluetooth"
    private const val QUEUE_LIMIT = 1024
    private const val PERMISSION_REQUEST = 0x4E42
    private const val GATT_TIMEOUT_MS = 20_000L

    /** Android turns a scan that runs for 30 minutes into an opportunistic one: restart before that. */
    private const val SCAN_RESTART_MS = 25L * 60 * 1000

    private val leResults = ConcurrentLinkedQueue<ScanResult>()
    private val classicResults = ConcurrentLinkedQueue<Intent>()
    private val main = Handler(Looper.getMainLooper())

    /** Devices seen by the BLE scan, so [inspect] connects with the right (public or random) address type. */
    private val recentDevices = object : LinkedHashMap<String, BluetoothDevice>(64, 0.75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, BluetoothDevice>?) = size > 512
    }

    @Volatile private var scanning = 0
    @Volatile private var lowLatency = true
    @Volatile private var lastError = 0
    private var appContext: Context? = null
    private var receiverRegistered = false

    private val scanCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) = offer(result)

        override fun onBatchScanResults(results: MutableList<ScanResult>) = results.forEach(::offer)

        override fun onScanFailed(errorCode: Int) {
            lastError = errorCode
            Log.w(TAG, "BLE scan failed: $errorCode")
        }
    }

    private val classicReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.action) {
                BluetoothDevice.ACTION_FOUND -> {
                    classicResults.add(intent)
                    while (classicResults.size > QUEUE_LIMIT) classicResults.poll()
                }
                // An inquiry lasts about 12 seconds: start the next one while the program wants Classic results.
                BluetoothAdapter.ACTION_DISCOVERY_FINISHED -> if (scanning and MODE_CLASSIC != 0) {
                    main.postDelayed({ if (scanning and MODE_CLASSIC != 0) startDiscovery(context) }, 1500)
                }
            }
        }
    }

    private val restartLe = object : Runnable {
        override fun run() {
            val context = appContext ?: return
            if (scanning and MODE_LE == 0) return
            stopLe(context)
            startLe(context)
            main.postDelayed(this, SCAN_RESTART_MS)
        }
    }

    private fun offer(result: ScanResult) {
        leResults.add(result)
        while (leResults.size > QUEUE_LIMIT) leResults.poll()
        synchronized(recentDevices) { recentDevices[result.device.address] = result.device }
    }

    private fun adapter(context: Context): BluetoothAdapter? =
        (context.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager)?.adapter

    /** Runtime permissions this app needs on this phone, for its target SDK. */
    private fun neededPermissions(context: Context): List<String> {
        val location = listOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION)
        val target = context.applicationInfo.targetSdkVersion
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && target >= Build.VERSION_CODES.S) {
            listOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT) + location
        } else {
            location
        }
    }

    private fun missingPermissions(context: Context): List<String> =
        neededPermissions(context).filter { context.checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }

    private fun locationEnabled(context: Context): Boolean {
        val manager = context.getSystemService(Context.LOCATION_SERVICE) as? LocationManager ?: return true
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            manager.isLocationEnabled
        } else {
            @Suppress("DEPRECATION")
            Settings.Secure.getInt(context.contentResolver, Settings.Secure.LOCATION_MODE, 0) != 0
        }
    }

    /** [UNSUPPORTED], [OFF], [NO_PERMISSION], [LOCATION_OFF] or [READY]. Cheap: programs may ask every frame. */
    @JvmStatic
    fun status(context: Context): Int {
        val adapter = adapter(context) ?: return UNSUPPORTED
        if (!context.packageManager.hasSystemFeature(PackageManager.FEATURE_BLUETOOTH) &&
            !context.packageManager.hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE)
        ) {
            return UNSUPPORTED
        }
        if (missingPermissions(context).isNotEmpty()) return NO_PERMISSION
        val enabled = try {
            adapter.isEnabled
        } catch (_: SecurityException) {
            return NO_PERMISSION
        }
        if (!enabled) return OFF
        if (!locationEnabled(context)) return LOCATION_OFF
        return READY
    }

    /** Shows Android's permission dialog for whatever [status] found missing. The answer shows up in [status]. */
    @JvmStatic
    fun requestPermissions(activity: Activity) {
        val missing = missingPermissions(activity)
        if (missing.isEmpty()) return
        activity.runOnUiThread { activity.requestPermissions(missing.toTypedArray(), PERMISSION_REQUEST) }
    }

    /**
     * Starts scanning in [modes] ([MODE_LE], [MODE_CLASSIC] or both) and returns [status]; nothing
     * starts unless it is [READY]. [lowLatency] scans continuously (more results, more battery);
     * otherwise Android's balanced duty cycle is used. Calling it again changes the modes.
     */
    @JvmStatic
    fun start(activity: Activity, modes: Int, lowLatency: Boolean): Int {
        val status = status(activity)
        if (status != READY) return status
        val context = activity.applicationContext
        appContext = context
        main.post {
            val restartLeScan = scanning and MODE_LE != 0 && this.lowLatency != lowLatency
            if (restartLeScan || modes and MODE_LE == 0) stopLe(context)
            if (modes and MODE_CLASSIC == 0) stopClassic(context)
            this.lowLatency = lowLatency
            val before = scanning
            scanning = modes
            if (modes and MODE_LE != 0 && (before and MODE_LE == 0 || restartLeScan)) {
                startLe(context)
                main.removeCallbacks(restartLe)
                main.postDelayed(restartLe, SCAN_RESTART_MS)
            }
            if (modes and MODE_CLASSIC != 0 && before and MODE_CLASSIC == 0) {
                registerReceiver(context)
                startDiscovery(context)
            }
        }
        return status
    }

    /** Stops every scan. Also call it when the program ends: Android keeps scanning for the app otherwise. */
    @JvmStatic
    fun stop(activity: Activity) {
        val context = activity.applicationContext
        main.post {
            scanning = 0
            main.removeCallbacks(restartLe)
            stopLe(context)
            stopClassic(context)
        }
        leResults.clear()
        classicResults.clear()
    }

    /** The oldest BLE advertisement not taken yet, or null. */
    @JvmStatic
    fun pollLe(): ScanResult? = leResults.poll()

    /** The oldest Classic `BluetoothDevice.ACTION_FOUND` broadcast not taken yet, or null (extras: device, RSSI, class, name). */
    @JvmStatic
    fun pollClassic(): Intent? = classicResults.poll()

    /** The last `ScanCallback.SCAN_FAILED_*` code, 0 if the BLE scan never failed. */
    @JvmStatic
    fun lastError(): Int = lastError

    /** Opens [SETTINGS_BLUETOOTH], [SETTINGS_LOCATION] or [SETTINGS_APP]. Returns false if no such screen exists. */
    @JvmStatic
    fun openSettings(activity: Activity, which: Int): Boolean {
        val intents = when (which) {
            SETTINGS_BLUETOOTH -> listOf(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), Intent(Settings.ACTION_BLUETOOTH_SETTINGS))
            SETTINGS_LOCATION -> listOf(Intent(Settings.ACTION_LOCATION_SOURCE_SETTINGS))
            else -> listOf(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", activity.packageName, null)))
        }
        for (intent in intents) {
            try {
                activity.startActivity(intent)
                return true
            } catch (_: ActivityNotFoundException) {
                // Try the next screen.
            } catch (_: SecurityException) {
                // ACTION_REQUEST_ENABLE without BLUETOOTH_CONNECT on Android 12+.
            }
        }
        return false
    }

    // ------------------------------------------------------------------ GATT inspection

    @Volatile private var inspection: Inspection? = null

    /**
     * Connects to the BLE device at [address], discovers its services and reads characteristics,
     * then disconnects. Only the standard public ones (GAP, Device Information, Battery, TX power)
     * are read unless [readAll]: reading a protected characteristic makes Android start pairing.
     * Nothing is ever written. Returns false while another inspection runs or if [address] is invalid.
     * Follow it with [inspection].
     */
    @JvmStatic
    fun inspect(activity: Activity, address: String, readAll: Boolean): Boolean {
        if (inspection?.finished == false) return false
        if (!BluetoothAdapter.checkBluetoothAddress(address)) return false
        val adapter = adapter(activity) ?: return false
        val device = synchronized(recentDevices) { recentDevices[address] } ?: adapter.getRemoteDevice(address)
        val job = Inspection(readAll)
        inspection = job
        job.begin(activity.applicationContext, device)
        return true
    }

    /**
     * The report of the last [inspect], one item per line, growing while it runs:
     * `P <text>` progress, `S <uuid> <primary|secondary>` a service, `C <uuid> <properties>` a
     * characteristic of the last service (properties as hex), `D <uuid>` a descriptor of the last
     * characteristic, `V <index> <status> <hex>` the value read from the index-th characteristic
     * (counted from 0 over the whole report; status 0 is success), `E <text>` an error, and
     * finally `END`. Null before the first inspection.
     */
    @JvmStatic
    fun inspection(): String? = inspection?.report()

    /** Services whose characteristics are public on every device; others may need pairing. */
    private val PUBLIC_SERVICES = setOf(0x1800, 0x180A, 0x180F, 0x1804).map(::sigUuid).toSet()

    private fun sigUuid(short: Int): UUID = UUID(0x0000000000001000L or (short.toLong() shl 32), -0x7fffff7fa064cb05L)

    private class Inspection(val readAll: Boolean) : BluetoothGattCallback() {
        private val lines = ArrayList<String>()
        private val indexes = IdentityHashMap<BluetoothGattCharacteristic, Int>()
        private val queue = ArrayDeque<BluetoothGattCharacteristic>()
        private var gatt: BluetoothGatt? = null

        @Volatile var finished = false
            private set

        private val timeout = Runnable { finish("timed out") }

        fun report(): String = synchronized(lines) { lines.joinToString("\n") }

        private fun line(text: String) = synchronized(lines) { lines.add(text) }

        fun begin(context: Context, device: BluetoothDevice) {
            line("P connecting to ${device.address}")
            main.postDelayed(timeout, GATT_TIMEOUT_MS)
            main.post {
                try {
                    gatt = device.connectGatt(context, false, this, BluetoothDevice.TRANSPORT_LE)
                    if (gatt == null) finish("connectGatt returned null")
                } catch (e: SecurityException) {
                    finish("no permission to connect (${e.message})")
                } catch (e: IllegalArgumentException) {
                    finish("cannot connect: ${e.message}")
                }
            }
        }

        override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
            if (finished) return
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                line("P connected, discovering services")
                main.post { runCatching { if (!gatt.discoverServices()) finish("service discovery did not start") } }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                finish("disconnected by the device (status $status)")
            }
        }

        override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
            if (finished) return
            if (status != BluetoothGatt.GATT_SUCCESS) return finish("service discovery failed (status $status)")
            var index = 0
            for (service in gatt.services) {
                val kind = if (service.type == BluetoothGattService.SERVICE_TYPE_PRIMARY) "primary" else "secondary"
                line("S ${service.uuid} $kind")
                for (characteristic in service.characteristics) {
                    line("C ${characteristic.uuid} ${Integer.toHexString(characteristic.properties)}")
                    characteristic.descriptors.forEach { line("D ${it.uuid}") }
                    indexes[characteristic] = index++
                    val readable = characteristic.properties and BluetoothGattCharacteristic.PROPERTY_READ != 0
                    if (readable && (readAll || service.uuid in PUBLIC_SERVICES)) queue.add(characteristic)
                }
            }
            line("P reading ${queue.size} characteristic(s)")
            main.post { readNext() }
        }

        private fun readNext() {
            if (finished) return
            val gatt = gatt ?: return
            while (true) {
                val next = queue.removeFirstOrNull() ?: return finish(null)
                val started = try {
                    gatt.readCharacteristic(next)
                } catch (_: SecurityException) {
                    false
                }
                if (started) return
                line("V ${indexes[next]} -1 ")
            }
        }

        @Deprecated("Deprecated in Java")
        @Suppress("DEPRECATION")
        override fun onCharacteristicRead(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, status: Int) {
            // Android 13 calls the newer overload, whose default implementation calls this one with the value set.
            val value = if (status == BluetoothGatt.GATT_SUCCESS) characteristic.value ?: ByteArray(0) else ByteArray(0)
            line("V ${indexes[characteristic]} $status ${value.joinToString("") { "%02x".format(it) }}")
            main.post { readNext() }
        }

        fun finish(error: String?) {
            main.post {
                if (finished) return@post
                if (error != null) line("E $error")
                line("END")
                finished = true
                main.removeCallbacks(timeout)
                gatt?.let {
                    runCatching { it.disconnect() }
                    runCatching { it.close() }
                }
                gatt = null
            }
        }
    }

    // ------------------------------------------------------------------ scanning

    private fun startLe(context: Context) {
        val adapter = adapter(context) ?: return
        try {
            val scanner = adapter.bluetoothLeScanner ?: return
            val settings = ScanSettings.Builder()
                .setScanMode(if (lowLatency) ScanSettings.SCAN_MODE_LOW_LATENCY else ScanSettings.SCAN_MODE_BALANCED)
                .setCallbackType(ScanSettings.CALLBACK_TYPE_ALL_MATCHES)
                .setMatchMode(ScanSettings.MATCH_MODE_AGGRESSIVE)
                .setNumOfMatches(ScanSettings.MATCH_NUM_MAX_ADVERTISEMENT)
                .setReportDelay(0)
            // Extended advertising (Bluetooth 5): longer payloads, the 2M and Coded PHYs.
            if (adapter.isLeExtendedAdvertisingSupported) {
                settings.setLegacy(false).setPhy(ScanSettings.PHY_LE_ALL_SUPPORTED)
            }
            lastError = 0
            scanner.startScan(null, settings.build(), scanCallback)
        } catch (e: RuntimeException) {
            // SecurityException without the permission, IllegalStateException when Bluetooth just went off.
            Log.w(TAG, "Could not start the BLE scan", e)
        }
    }

    private fun stopLe(context: Context) {
        try {
            adapter(context)?.bluetoothLeScanner?.stopScan(scanCallback)
        } catch (e: RuntimeException) {
            Log.w(TAG, "Could not stop the BLE scan", e)
        }
    }

    private fun registerReceiver(context: Context) {
        if (receiverRegistered) return
        val filter = IntentFilter().apply {
            addAction(BluetoothDevice.ACTION_FOUND)
            addAction(BluetoothAdapter.ACTION_DISCOVERY_FINISHED)
        }
        // System broadcasts only: the receiver need not be exported.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            context.registerReceiver(classicReceiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            context.registerReceiver(classicReceiver, filter)
        }
        receiverRegistered = true
    }

    private fun startDiscovery(context: Context) {
        try {
            val adapter = adapter(context) ?: return
            if (!adapter.isDiscovering) adapter.startDiscovery()
        } catch (e: RuntimeException) {
            Log.w(TAG, "Could not start Classic discovery", e)
        }
    }

    private fun stopClassic(context: Context) {
        try {
            adapter(context)?.cancelDiscovery()
        } catch (e: RuntimeException) {
            Log.w(TAG, "Could not stop Classic discovery", e)
        }
        if (receiverRegistered) {
            runCatching { context.unregisterReceiver(classicReceiver) }
            receiverRegistered = false
        }
    }
}
