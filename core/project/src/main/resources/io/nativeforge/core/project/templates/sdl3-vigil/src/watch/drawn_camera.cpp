#include "watch/drawn_camera.h"

#include <algorithm>
#include <cmath>

#include "base/clock.h"

namespace vigil::watch {
namespace {

constexpr int kLuma = DrawnCamera::kWidth * DrawnCamera::kHeight;
constexpr int64_t kFrameEvery = 50;  // milliseconds
// One round of the story, in milliseconds.
constexpr int64_t kRound = 60'000, kWalkFrom = 12'000, kWalkTo = 24'000, kLampFrom = 34'000, kLampTo = 42'000, kHandFrom = 50'000, kHandTo = 54'000;
constexpr uint8_t kNeutral = 128;

uint8_t toByte(int value) { return static_cast<uint8_t>(std::clamp(value, 0, 255)); }

// Wall, floor, window and door, with enough texture for the detector to recognise the place.
uint8_t roomAt(int x, int y) {
    if (x > 70 && x < 210 && y > 80 && y < 230) return (x - 70) % 70 < 4 || (y - 80) % 75 < 4 ? 190 : 62;  // window
    if (x > 455 && x < 560 && y > 130 && y < 380) return x < 460 || x > 555 || y < 135 ? 170 : 96;        // door
    if (y > 380) return static_cast<uint8_t>(70 + (y - 380) / 5 + ((x + 2 * y) / 40 % 2) * 14);           // floor
    if (y > 368) return 160;                                                                                // skirting board
    return static_cast<uint8_t>(138 - y / 14 + (x / 32 + y / 32) % 2 * 5);                                  // wall
}

}  // namespace

bool DrawnCamera::start(const CameraRequest&) {
    working_ = true;
    started_ = next_ = steadyMs();
    return true;
}

bool DrawnCamera::nextFrame(CameraFrame& frame) {
    const int64_t now = steadyMs();
    if (!working_ || now < next_) return false;
    next_ = now + kFrameEvery;
    draw(now - started_);
    frame.image = image();
    frame.rotation = 0;
    return true;
}

media::YuvImage DrawnCamera::image() const {
    const uint8_t* chroma = pixels_.data() + kLuma;
    return {pixels_.data(), chroma, chroma + kLuma / 4, kWidth, kHeight, kWidth, kWidth / 2, 1};
}

void DrawnCamera::draw(int64_t milliseconds) {
    if (room_.empty()) {
        room_.resize(kLuma);
        for (int y = 0; y < kHeight; y++) {
            for (int x = 0; x < kWidth; x++) room_[static_cast<size_t>(y * kWidth + x)] = roomAt(x, y);
        }
    }
    const int64_t time = milliseconds % kRound;
    pixels_.assign(kLuma * 3 / 2, kNeutral);
    std::copy(room_.begin(), room_.end(), pixels_.begin());
    if (time > kWalkFrom && time < kWalkTo) {
        const auto way = static_cast<double>(time - kWalkFrom) / (kWalkTo - kWalkFrom);
        drawPerson(static_cast<int>(-60 + way * (kWidth + 120)), time);
    }
    const bool lamp = time > kLampFrom && time < kLampTo, hand = time > kHandFrom && time < kHandTo;
    for (int i = 0; i < kLuma; i++) {
        uint8_t& pixel = pixels_[static_cast<size_t>(i)];
        if (hand) pixel = 14;
        if (lamp) {
            const double distance = std::hypot(i % kWidth - 330, i / kWidth - 60);
            pixel = toByte(pixel + static_cast<int>(120 / (1 + distance * distance / 9000)));
        }
        noise_ = noise_ * 1664525 + 1013904223;
        pixel = toByte(pixel + static_cast<int>(noise_ >> 29) - 4);
    }
}

void DrawnCamera::drawPerson(int x, int64_t time) {
    constexpr int kFeet = 440;
    const auto swing = static_cast<int>(26 * std::sin(static_cast<double>(time) / 150));
    // Legs, arms, body, neck and a round head.
    for (int row = 0; row < 130; row++) {
        const int y = kFeet - row, spread = swing * (130 - row) / 130;
        drawBox(x - 13 + spread, y, x + 7 + spread, y + 1, 34, 140, 122);
        drawBox(x - 7 - spread, y, x + 13 - spread, y + 1, 40, 140, 122);
    }
    for (int row = 0; row < 95; row++) {
        const int y = kFeet - 220 + row, spread = swing * row / 130;
        drawBox(x - 34 - spread, y, x - 21 - spread, y + 1, 204, 110, 150);
        drawBox(x + 21 + spread, y, x + 34 + spread, y + 1, 204, 110, 150);
    }
    drawBox(x - 25, kFeet - 228, x + 25, kFeet - 125, 216, 110, 150);
    drawBox(x - 7, kFeet - 240, x + 7, kFeet - 226, 165, 110, 155);
    for (int row = -21; row <= 21; row++) {
        const int half = static_cast<int>(17 * std::sqrt(1 - row * row / 441.0));
        drawBox(x - half, kFeet - 258 + row, x + half, kFeet - 257 + row, row < -6 ? 40 : 168, 112, 150);
    }
}

void DrawnCamera::drawBox(int left, int top, int right, int bottom, uint8_t y, uint8_t u, uint8_t v) {
    left = std::clamp(left, 0, kWidth);
    right = std::clamp(right, left, kWidth);
    for (int row = std::max(top, 0); row < std::min(bottom, kHeight); row++) {
        std::fill_n(pixels_.begin() + row * kWidth + left, right - left, y);
        const int start = row / 2 * (kWidth / 2) + left / 2, count = (right - left) / 2;
        std::fill_n(pixels_.begin() + kLuma + start, count, u);
        std::fill_n(pixels_.begin() + kLuma * 5 / 4 + start, count, v);
    }
}

}  // namespace vigil::watch
