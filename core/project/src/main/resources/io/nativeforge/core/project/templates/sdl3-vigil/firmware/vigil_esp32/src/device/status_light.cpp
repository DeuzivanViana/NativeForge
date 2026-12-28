#include "status_light.h"

#include <Arduino.h>

namespace vigil::device {
namespace {

struct Blink {
    uint32_t period, lit;  // milliseconds
};

Blink blinkOf(StatusLight::Mode mode) {
    switch (mode) {
        case StatusLight::Mode::NotSetUp: return {200, 100};
        case StatusLight::Mode::Connecting: return {1000, 500};
        case StatusLight::Mode::Watching: return {3000, 40};
        case StatusLight::Mode::Alarm: break;
    }
    return {1, 1};
}

}  // namespace

void StatusLight::begin() {
    if (pin_ >= 0) pinMode(static_cast<uint8_t>(pin_), OUTPUT);
}

void StatusLight::update() {
    if (pin_ < 0) return;
    const Blink blink = blinkOf(mode_);
    digitalWrite(static_cast<uint8_t>(pin_), millis() % blink.period < blink.lit ? HIGH : LOW);
}

}  // namespace vigil::device
