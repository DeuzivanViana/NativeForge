#include "alarm_board.h"

#include <Arduino.h>

namespace vigil::device {
namespace {

constexpr unsigned long kBaud = 9600;
constexpr uint32_t kSendEvery = 500, kLostAfter = 3000;  // milliseconds

}  // namespace

void AlarmBoard::begin() {
    if (isUsed()) Serial1.begin(kBaud, SERIAL_8N1, static_cast<int8_t>(rxPin_), static_cast<int8_t>(txPin_));
}

void AlarmBoard::update() {
    if (!isUsed()) return;
    while (Serial1.available() > 0) {
        const char c = static_cast<char>(Serial1.read());
        if (c != '\n') {
            // A wire that is not connected picks up noise: only the two known lines count.
            line_ = line_.size() < 4 ? line_ + c : std::string();
            continue;
        }
        if (line_ == "H0" || line_ == "H1") {
            warm_ = line_ == "H1";
            everHeard_ = true;
            lastHeard_ = millis();
        }
        line_.clear();
    }
    if (millis() - lastSent_ < kSendEvery) return;
    lastSent_ = millis();
    Serial1.printf("A%d\n", static_cast<int>(kind_));
}

vision::Heat AlarmBoard::heat() const {
    if (!everHeard_ || millis() - lastHeard_ > kLostAfter) return vision::Heat::NoSensor;
    return warm_ ? vision::Heat::Body : vision::Heat::Nothing;
}

}  // namespace vigil::device
