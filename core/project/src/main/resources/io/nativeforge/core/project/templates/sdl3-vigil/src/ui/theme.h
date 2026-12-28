// The look, in one place: graphite and bone, with color only for what was detected. The web panel uses the same values.
// Lengths are in layout units: a phone is 360 wide.
#pragma once

#include "ui/geometry.h"
#include "vision/detection.h"

namespace vigil::ui {

namespace color {
constexpr Color ground{18, 19, 20};
constexpr Color surface{26, 27, 29};
constexpr Color raised{38, 40, 43};
constexpr Color line{52, 55, 59};
constexpr Color text{236, 233, 226};
constexpr Color muted{163, 161, 155};
constexpr Color faint{125, 123, 118};
constexpr Color good{63, 178, 127};
constexpr Color problem{255, 138, 128};
constexpr Color black{0, 0, 0};
}  // namespace color

constexpr Color colorOf(vision::Kind kind) {
    switch (kind) {
        case vision::Kind::Person: return {76, 141, 255};
        case vision::Kind::Motion: return {15, 157, 138};
        case vision::Kind::Light: return {192, 140, 0};
        case vision::Kind::Tamper: return {234, 90, 111};
        case vision::Kind::None: break;
    }
    return color::faint;
}

namespace size {
constexpr float gutter = 16, gap = 12, radius = 12, small = 8;
constexpr float control = 44;    // the height of what can be tapped
constexpr float tabs = 56;
constexpr float widest = 560;    // of a column of text on a tablet
}  // namespace size

}  // namespace vigil::ui
