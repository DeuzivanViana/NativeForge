// What the detector says about a frame.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vigil::vision {

// From the least to the most important: an event that has several takes the last one's name.
enum class Kind : uint8_t {
    None = 0,
    Light = 1,   // a new light, or the lights went on or off
    Motion = 2,  // something moves
    Person = 3,
    Tamper = 4,  // the camera was covered or turned
};
constexpr int kKinds = 5;

// A set of kinds, as bits.
constexpr uint8_t bitOf(Kind kind) { return static_cast<uint8_t>(1u << static_cast<unsigned>(kind)); }
constexpr uint8_t kEveryKind = bitOf(Kind::Light) | bitOf(Kind::Motion) | bitOf(Kind::Person) | bitOf(Kind::Tamper);

// Thousandths of the frame's width and height, so the numbers mean the same at every resolution.
struct Area {
    int16_t x = 0, y = 0, width = 0, height = 0;
};

struct Detection {
    Kind kind = Kind::None;
    uint8_t confidence = 0;  // percent
    Area area;
};

struct Analysis {
    static constexpr int kMostDetections = 6;

    std::array<Detection, kMostDetections> detections{};
    int count = 0;
    uint16_t activity = 0;   // thousandths of the frame that differ from the empty scene
    uint8_t brightness = 0;  // average of the frame, 0 to 255
    uint8_t noise = 0;       // how much the empty scene flickers, in tenths of a gray level
    bool learning = false;   // the scene is new or its light changed: nothing else can be seen yet

    void add(const Detection& detection) {
        if (count < kMostDetections) detections[static_cast<size_t>(count++)] = detection;
    }
    // The most important detection, or one of kind None.
    Detection strongest() const {
        Detection best;
        for (int i = 0; i < count; i++) {
            const Detection& candidate = detections[static_cast<size_t>(i)];
            const bool same = candidate.kind == best.kind;
            if (candidate.kind > best.kind || (same && candidate.confidence > best.confidence)) best = candidate;
        }
        return best;
    }
};

}  // namespace vigil::vision
