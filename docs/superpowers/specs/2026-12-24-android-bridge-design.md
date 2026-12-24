# Android bridge library: design

## Intent

Every example that used an Android API so far carried its own JNI code, and some needed a new
Kotlin helper in the program host. The owner wants reusable libraries so programs integrate with
the phone, usable from C and C++, also in exported apps, and an example that uses them.

## Which APIs need a bridge

* **NDK**: sensors, camera, audio, looper... C functions, nothing to bridge.
* **Java only, call and return** (clipboard, vibration, battery): JNI alone is enough. The bridge
  saves the boilerplate.
* **Java only, answers through a callback, an activity result or the UI thread** (dialogs, file
  picker, speech, location, fingerprint, NFC, Bluetooth): C++ cannot implement a Java interface,
  so a compiled Java or Kotlin class is needed. It must be in the host: programs have no dex.

## Shape

* `packages/android-bridge/`: C library `libnfandroid.so`, headers `nf/*.h` (C) and
  `nf/android.hpp` (C++17, header-only wrapper). Bundled package `android-bridge`, per ABI.
* `feature/runner/.../bridge/`: Kotlin side, in the IDE's hosts and in the runtime template, so
  the same program works after an export. Kept whole by `consumer-rules.pro`.
* Shared, not static: hosts load it with `System.load`, so `JNI_OnLoad` gets the VM and the app's
  class loader. Programs need no set-up call and no activity pointer, whatever the graphics library.
* One event queue. Requests take a number chosen by the program; the answer arrives in
  `nf_poll_event()`, read once per frame like SDL's events. No callbacks on foreign threads.
* Every function returns an `nf_result`. Without a host (a console program), `NF_UNAVAILABLE`.
* Text crosses JNI as UTF-8 bytes: JNI's own "modified UTF-8" breaks emoji.

## Modules

app (toast, links, share, permissions), device (battery, network, torch, brightness, theme),
haptics, clipboard, dialog, files (system picker), speech (speak and dictate), notify, location,
biometric.

## Rules

* The Kotlin names and signatures are public API, as with NfcReader: an installed library or an old
  program may call them. Add, don't change.
* Nothing blocks the program's thread waiting for the UI thread.
* A name that another app gives a picked file is untrusted: `ExternalFileName` cleans it.
* No permission is asked for by a call that needs it; the program asks with
  `nf_permission_request()`.

## Example

`sdl3-fieldbook` (C++, SDL3): a field journal. Notes are dictated or typed, stamped with place,
battery and time, read aloud, given photos through the picker, locked with the fingerprint,
exported and shared, with reminders as notifications.
