// Short names for logs, the web panel and the ESP32's console.
#pragma once

#include "detection.h"
#include "motion_detector.h"

namespace vigil::vision {

constexpr const char* nameOf(Kind kind) {
    switch (kind) {
        case Kind::Light: return "light";
        case Kind::Motion: return "motion";
        case Kind::Person: return "person";
        case Kind::Tamper: return "tamper";
        case Kind::None: break;
    }
    return "none";
}

constexpr const char* nameOf(Heat heat) {
    switch (heat) {
        case Heat::Nothing: return "nothing";
        case Heat::Body: return "body";
        case Heat::NoSensor: break;
    }
    return "none";
}

}  // namespace vigil::vision
