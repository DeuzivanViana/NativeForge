// Turns what the detector sees into a decision: record now, or not.
#pragma once

#include <cstdint>

#include "motion_detector.h"

namespace vigil::vision {

// An event from its first proof until it has been quiet for a while.
struct Alarm {
    bool active = false;
    Kind kind = Kind::None;  // the most important thing seen in this event
    uint8_t confidence = 0;
};

struct Verdict {
    Analysis analysis;
    Alarm alarm;
};

class Watcher {
public:
    explicit Watcher(DetectorLimits limits = {}) : detector_(limits) {}

    void configure(const DetectionSettings& settings);
    Verdict look(const GrayImage& frame, uint32_t now, Heat heat = Heat::NoSensor);

private:
    void updateAlarm(const Analysis& analysis, uint32_t now);

    DetectionSettings settings_;
    MotionDetector detector_;
    Alarm alarm_;
    uint32_t lastSeen_ = 0;
};

}  // namespace vigil::vision
