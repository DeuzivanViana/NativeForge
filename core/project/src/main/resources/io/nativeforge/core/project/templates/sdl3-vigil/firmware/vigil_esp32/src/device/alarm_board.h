// The optional Arduino next to the ESP32: it has a heat sensor (PIR), a buzzer and a light. Both talk in short lines:
//   ESP32 -> Arduino   "A0" to "A4", the kind of the current alarm, twice a second
//   Arduino -> ESP32   "H0" or "H1", whether the sensor feels a warm body
// Without the board nothing arrives, and the ESP32 works with the pictures alone.
#pragma once

#include <cstdint>
#include <string>

#include "../shared/vision/watcher.h"

namespace vigil::device {

class AlarmBoard {
public:
    AlarmBoard(int rxPin, int txPin) : rxPin_(rxPin), txPin_(txPin) {}

    void begin();
    void update();

    void report(vision::Kind kind) { kind_ = kind; }
    vision::Heat heat() const;

private:
    bool isUsed() const { return rxPin_ >= 0 && txPin_ >= 0; }

    int rxPin_, txPin_;
    vision::Kind kind_ = vision::Kind::None;
    std::string line_;
    bool everHeard_ = false, warm_ = false;
    uint32_t lastHeard_ = 0, lastSent_ = 0;
};

}  // namespace vigil::device
