// What depends on your wiring and board. Nothing secret belongs here: Wi-Fi and pairing are typed in the Serial Monitor.
#pragma once

#include <cstdint>

namespace vigil::config {

constexpr char kDeviceName[] = "ESP32";  // shown on the phone, at most 32 plain characters

// The light on most ESP32 boards. -1 when there is none.
constexpr int kStatusLedPin = 2;

// The optional Arduino with the heat sensor and the buzzer, see README.md. These pins are free on the ESP32 DevKit;
// -1 when there is no such board.
constexpr int kAlarmBoardRx = 16;  // from the Arduino's pin 11, through the two resistors
constexpr int kAlarmBoardTx = 17;  // to the Arduino's pin 10

// The largest picture. It is the largest piece of memory: a plain ESP32 has room for 320 x 240.
constexpr uint32_t kFramePixels = 320 * 240;
constexpr uint32_t kFramePixelsWithPsram = 640 * 480;

// Cells along the picture's long side. With PSRAM and an ESP32-S3, 120 also finds smaller things.
constexpr int kGridSide = 80;
constexpr int kWindowsPerFrame = 6;

constexpr uint32_t kRetryPause = 2000;  // milliseconds between connections

}  // namespace vigil::config
