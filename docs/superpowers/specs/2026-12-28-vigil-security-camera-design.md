# Vigil: a security camera of a phone, with an optional ESP32

Example `sdl3-vigil`. Asked for by the owner on 2026-12-28: a modular security camera with a phone, an ESP32 and an Arduino,
precise about people, new lights and movement, with a web panel served by the phone, "elite" security, and code that can grow
(a camera on the ESP32 later). The same day they decided that the phone must not depend on the ESP32.

## Decisions

* **The phone is complete.** Detector, recording and web panel run on it. An ESP32 may take over the analysis; `Guard` sees both
  as an `Analyzer` and goes back to the phone when the ESP32 is silent for 1.5 s.
* **One detector for both**, plain C++ inside the sketch (`firmware/vigil_esp32/src/shared`), because the Arduino IDE compiles
  only the sketch's folder. The phone's CMake builds the same files.
* **Classical vision, not a neural network**: background model, tracking, HOG and a linear SVM with OpenCV's Daimler weights. It
  fits a plain ESP32 without PSRAM and needs no model download.
* **Mbed TLS as a new bundled package** (`mbedtls`), used on the phone and present in the ESP32's own core. No own cryptography.
* **One-time codes instead of a password**, fingerprints shown on the phone instead of a certificate authority.
* **android-bridge 1.3** gets `nf/secret.h` (Android Keystore), the only Java API that was missing.
* **SDL3 with an immediate-mode toolkit** in the example, so what is on the screen is always the current state.
* **Desktop builds** use a drawn scene, which is also the test camera.

The project's own `docs/` describe architecture, detection, protocol and security in detail.
