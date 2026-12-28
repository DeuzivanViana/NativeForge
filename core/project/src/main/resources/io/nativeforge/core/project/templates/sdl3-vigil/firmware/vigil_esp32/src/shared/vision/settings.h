#pragma once

#include <cstdint>

#include "detection.h"

namespace vigil::vision {

enum class Sensitivity : uint8_t { Low = 0, Normal = 1, High = 2 };

// What the user chooses. The phone sends it to the ESP32.
struct DetectionSettings {
    Sensitivity sensitivity = Sensitivity::Normal;
    uint8_t kinds = kEveryKind;  // which kinds start a recording, see bitOf()
    uint8_t quietSeconds = 6;    // a recording ends after this long without anything
};

}  // namespace vigil::vision
