# Bluetooth scanner example (Halo) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A raylib C++ example, "Bluetooth scanner (Halo)", that lists nearby BLE and Classic devices with decoded technical data, plus the host helper and permissions it needs.

**Architecture:** `feature/runner`'s new `BluetoothScanner` object queues Android's own scan objects and runs GATT inspections; the example reads them through JNI on a worker thread (`platform.cpp`), parses advertising bytes itself (`adv.cpp`), keeps per-device statistics (`devices.cpp`) and draws with raylib (`ui.cpp`, `screens.cpp`, `main.cpp`). A demo source (`demo.cpp`) feeds synthetic advertisements through the same parser.

**Tech Stack:** Kotlin (Android Bluetooth APIs), C++17, raylib 6.2 on NativeActivity, JNI.

**Spec:** `docs/superpowers/specs/2026-12-14-bluetooth-scanner-example-design.md`

## Global Constraints

* Template id `raylib-bluetooth`, display name "Bluetooth scanner (Halo)", C++ only, runtime NATIVE_ACTIVITY, packages `raylib`, linker flags `-landroid -llog`.
* Export permissions: the new `AppPermission.BLUETOOTH` group plus `AppPermission.LOCATION`.
* IDE targetSdk stays 28; no version bump.
* Helper JNI names/signatures are public API: `status(Context)I`, `requestPermissions(Activity)V`, `start(Activity,I,Z)I`, `stop(Activity)V`, `pollLe()Landroid/bluetooth/le/ScanResult;`, `pollClassic()Landroid/content/Intent;`, `openSettings(Activity,I)Z`, `inspect(Activity,String,Z)Z`, `inspection()Ljava/lang/String;`.
* Code, comments, docs in English. No writes to remote devices.

## Review Focus

* Truncated or malformed AD structures (length 0, length past the end): parser stops cleanly, keeps what it read.
* Bluetooth off / permission denied / location off while scanning: status shown with a fix button, no crash, scan resumes after the fix.
* Hundreds of results per second: JNI drained on a worker thread with local frames, render thread never blocks on JNI.
* Devices rotating random addresses: list stays bounded (forget devices not seen for a while).
* Read of a protected GATT characteristic: only when "read all" is on.

---

### Task 1: Bluetooth export permission group
**Files:** `core/project/.../model/ProjectConfig.kt`, `core/project/src/test/.../model/AppPermissionTest.kt`
- [ ] Test: `BLUETOOTH` covers `BLUETOOTH`, `BLUETOOTH_ADMIN`, `BLUETOOTH_SCAN`, `BLUETOOTH_CONNECT`, is `runtime`; custom-name tests use a name no group covers.
- [ ] Add the enum entry; run `:core:project:test`; commit.

### Task 2: Host helper and IDE permissions
**Files:** create `feature/runner/.../BluetoothScanner.kt`; modify `app/src/main/AndroidManifest.xml`
- [ ] Status codes: 0 UNSUPPORTED, 1 OFF, 2 NO_PERMISSION, 3 LOCATION_OFF, 4 READY. Start flags: bit0 BLE, bit1 Classic; `lowLatency` boolean.
- [ ] BLE: `ScanSettings` (low latency or balanced, all matches, `setLegacy(false)` on 26+); queue limit 512. Classic: receiver for FOUND / DISCOVERY_FINISHED (restart while on). GATT: connect LE, discover, read public characteristics (or all), 10 s budget, report lines `S uuid`, `C uuid props hexvalue`, `D uuid`, `E message`, `END`.
- [ ] Manifest: `BLUETOOTH`, `BLUETOOTH_ADMIN`, `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`, optional `bluetooth`/`bluetooth_le` features. Commit (compiled by CI).

### Task 3: Advertising parser and decoders
**Files:** `templates/raylib-bluetooth/halo.h`, `adv.cpp`, `names.cpp`
- [ ] Local harness (not committed) asserts: flags, names, 16/32/128-bit UUID lists, TX power, appearance, manufacturer and service data split; iBeacon, AltBeacon, Eddystone UID/URL/TLM, Ruuvi v5, Swift Pair, CDP, Fast Pair, Apple TLV types; malformed lengths.
- [ ] Implement; run the harness with host clang++; commit.

### Task 4: Device statistics
**Files:** `devices.cpp`
- [ ] Harness asserts EMA, min/max/avg/stddev, interval median, distance from measured power, forgetting stale devices, address type from top bits.

### Task 5: Platform (JNI) and demo source
**Files:** `platform.cpp`, `demo.cpp`
- [ ] Worker thread drains `pollLe`/`pollClassic` with `PushLocalFrame`; reads adapter features; GATT report parsing; clipboard. Demo on non-Android and on request.

### Task 6: UI
**Files:** `ui.h`, `ui.cpp`, `screens.cpp`, `main.cpp`
- [ ] Tabs DEVICES / RADAR / ADAPTER, device page with GATT, status banner with fixes. Check visually with a desktop raylib build in demo mode under Xvfb.

### Task 7: Registration and docs
**Files:** `ProjectTemplates.kt`, `AndroidApiTemplatesTest.kt`, `README.md`, `docs/ROADMAP.md`
- [ ] Test: files list, packages, permissions, helper signatures present in `platform.cpp`, no GATT write calls. Run `:core:project:test`; commit; PR.
