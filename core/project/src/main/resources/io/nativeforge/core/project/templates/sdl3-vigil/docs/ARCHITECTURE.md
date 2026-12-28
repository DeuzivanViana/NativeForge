# Architecture

```
            phone                                             ESP32 (optional)
  Camera ──> Guard ──> Analyzer ─┬─ LocalAnalyzer ─┐
               │                 │                 ├─ vision/Watcher   the same code
               │                 └─ DeviceLink ────┼── TLS ──> DeviceSession ─> vision/Watcher
               ├──> Recorder ──> ClipStore         │                            └─ PIR heat sensor
               └──> status  ──> screens, WebPanel ─── HTTPS ──> browser
```

`Guard` runs the watch. It knows a `Camera` that gives pictures and an `Analyzer` that says what is in them, and does not care
which ones they are. That is why the phone needs no ESP32: `LocalAnalyzer` and `DeviceLink` are two of the same kind, and
`Guard` uses the second while it answers within a second and a half.

## Folders

Each folder of `src/` is a library that may only include the ones it lists, checked by `tests/layering_test.cpp`.

| Folder | What it has | May use |
| --- | --- | --- |
| `base` | clock, JSON | |
| `firmware/vigil_esp32/src/shared/vision` | the detector, for phone and ESP32 | |
| `firmware/vigil_esp32/src/shared/link` | messages, pairing and the ESP32's side of the conversation | vision |
| `security` | encryption, certificate, logins | link |
| `media` | pictures, MP4 | |
| `storage` | encrypted recordings, settings, journal | security, media |
| `net` | TLS and HTTP servers | security |
| `watch` | `Guard`, cameras, analyzers, recorder, pairing | storage, net |
| `panel` | the web panel's server; its page is in `web/` | watch |
| `station` | puts all of the above together | panel |
| `ui` | the screens, on a `Canvas` | station |
| `platform` | SDL, Android's camera, encoder and Keystore | ui |

The shared code lives inside the sketch because the Arduino IDE only compiles what is in the sketch's folder. It includes
neither Arduino nor Android.

On the ESP32, `vigil_esp32.ino` connects small parts of `src/device/`: `network` (Wi-Fi and finding the phone), `console` (the
Serial Monitor), `storage`, `status_light`, `alarm_board` (the Arduino) and `analyst`, which gives pictures to the detector.

## Where to change what

| To | Change |
| --- | --- |
| detect a new kind of event | `vision/detection.h` (`Kind`), `vision/motion_detector.cpp`; then its name and color in `ui/words.cpp`, `ui/theme.h`, `web/js/format.js`, `web/app.css` |
| make it stricter or laxer | the constants at the top of each file in `vision/` |
| let something else analyse | a class like `watch/local_analyzer.h` |
| use another source of pictures | a class like `watch/drawn_camera.h`, returned by `makeCamera()` in `platform/` |
| act on an alarm | `Guard::followAlarm`; on the ESP32, `src/device/alarm_board.cpp` |
| add a setting | `storage/settings.*`, `panel/views.cpp` (`applyForm`), `ui/settings_screen.cpp`, `web/js/settings.js` |
| add a page to the panel | a file in `web/js/` like `recordings.js`, and one line in `web/js/app.js` |
| add a question to the panel's server | one line in `WebPanel::makeReads()` or `makeWrites()` |

## Giving the ESP32 its own camera

With an ESP32-CAM or an ESP32-S3 with a camera, the pictures no longer have to come from the phone:

1. In `src/device/`, write a `camera.h` that starts the board's camera with `esp_camera_init()` in `PIXFORMAT_GRAYSCALE`,
   `FRAMESIZE_QVGA`, and returns each frame as a `vision::GrayImage`.
2. In the main loop, give it to the same `FrameAnalyzer`. The detector does not change: it never knew where pictures come from.
3. To let the phone still record and show it, add a message to `link/messages.h` with the ESP32's picture (JPEG, which those
   cameras make themselves) next to the `Report`, and on the phone a `watch::Camera` whose `nextFrame()` returns the last one
   that arrived.

Pairing, encryption, storage, panel and screens stay as they are.

## Threads

- The window's thread draws and handles touches.
- `Guard` has one that owns the camera and the recorder.
- `LocalAnalyzer` has one, and each connection of the TLS servers has its own.
- `ClipStore` has one that turns finished recordings into MP4.

What they share is inside the class that owns it, behind that class's mutex, and leaves as a copy or as a `shared_ptr` to
something that no longer changes.
