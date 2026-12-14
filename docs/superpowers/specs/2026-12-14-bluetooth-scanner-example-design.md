# Bluetooth scanner example (Halo): design

## Intent

The owner asked for a new example built on a graphics library that finds nearby Bluetooth
devices and shows useful technical data about them, with a modern look aimed at experts.
It joins the "complete tool" examples (Inode, NetSpecter, TagShell) and shows how a native
program reaches an Android API that only reports through Java callbacks.

## Goals

* Live list of BLE and Classic devices: smoothed RSSI, sparkline, estimated distance, vendor,
  address type (public / random static / resolvable / non-resolvable), filters.
* Proximity radar (angle is arbitrary: Bluetooth gives no direction, the screen says so).
* Device page: RSSI chart with min/avg/max/stddev, observed advertising interval, PHYs,
  legacy/extended, connectable, TX power, flags, named service UUIDs, decoded manufacturer and
  service data (iBeacon, AltBeacon, Eddystone UID/URL/TLM/EID, Apple Continuity types,
  Microsoft Swift Pair / CDP, Google Fast Pair, Exposure Notification, Ruuvi RAWv2, tracker
  hints), Classic Class of Device, raw AD structures in hex.
* GATT inspection on demand: services, characteristics with properties, values of the public
  standard ones (GAP, Device Information, Battery); "read all" is opt-in because reading a
  protected characteristic makes Android start pairing.
* Adapter page: controller features (2M / Coded PHY, extended advertising, LE Audio...),
  counters, RSSI histogram, vendor breakdown. Copy a CSV of the devices to the clipboard.
* Demo mode with simulated devices (no Bluetooth, emulator, Linux computer), fed through the
  same advertising parser.

## Non-goals / anti-goals

* No writes to remote devices, no pairing initiated by default, no advertising.
* No "hacker" gimmicks (CRT, sounds): the look is modern and calm.
* No IDE-side UI changes beyond the export permission switch.

## Constraints

* The IDE targets SDK 28: legacy `BLUETOOTH`, `BLUETOOTH_ADMIN` and location permissions; the
  runtime location request is made by the program when it needs it.
* Exported apps target 35: `BLUETOOTH_SCAN` and `BLUETOOTH_CONNECT` are runtime permissions
  there, plus location (scan results are filtered without it unless `neverForLocation`, which
  the manifest patcher cannot express). `LauncherActivity` already asks for every declared
  runtime permission.

## Approaches

1. **raylib (NativeActivity) + host helper** (picked). raylib gives antialiased shapes, rounded
   rectangles and TTF text with little code, and NetSpecter already proves its JNI path.
2. SDL3 + SDL3_ttf like Inode: no antialiased primitives, the radar and charts would need
   hand-written geometry.
3. Slint: modern widgets for free, but a long on-device compile and awkward custom drawing
   (radar, charts).

Helper shape: `io.nativeforge.feature.runner.BluetoothScanner`, a thin object like `NfcReader`.
It queues platform objects (`ScanResult` for BLE, the `ACTION_FOUND` `Intent` for Classic) that
the program reads with ordinary JNI calls, so the example still teaches the Android API. GATT
needs a `BluetoothGattCallback`, so the helper runs the inspection and returns a line-based
text report the program parses.

## Left to the builder

File split, palette values, exact layout, table contents of company identifiers / UUID names
(only entries the builder is sure of; unknown ids are shown as numbers).
