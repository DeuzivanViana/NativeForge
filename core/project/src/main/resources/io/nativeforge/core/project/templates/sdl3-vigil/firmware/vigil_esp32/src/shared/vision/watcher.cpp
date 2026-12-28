#include "watcher.h"

#include <algorithm>

namespace vigil::vision {

void Watcher::configure(const DetectionSettings& settings) {
    settings_ = settings;
    detector_.configure(settings);
}

Verdict Watcher::look(const GrayImage& frame, uint32_t now, Heat heat) {
    Verdict verdict;
    verdict.analysis = detector_.analyze(frame, now, heat);
    updateAlarm(verdict.analysis, now);
    verdict.alarm = alarm_;
    return verdict;
}

void Watcher::updateAlarm(const Analysis& analysis, uint32_t now) {
    Detection cause;
    for (int i = 0; i < analysis.count; i++) {
        const Detection& detection = analysis.detections[static_cast<size_t>(i)];
        if ((settings_.kinds & bitOf(detection.kind)) != 0 && detection.kind >= cause.kind) cause = detection;
    }
    if (cause.kind == Kind::None) {
        if (alarm_.active && now - lastSeen_ >= settings_.quietSeconds * 1000u) alarm_ = {};
        return;
    }
    lastSeen_ = now;
    alarm_.active = true;
    if (cause.kind > alarm_.kind) {
        alarm_.kind = cause.kind;
        alarm_.confidence = cause.confidence;
    } else if (cause.kind == alarm_.kind) {
        alarm_.confidence = std::max(alarm_.confidence, cause.confidence);
    }
}

}  // namespace vigil::vision
