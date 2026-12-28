// Joins the detector with the ESP32: the heat sensor helps it, and the light and the buzzer show what it found.
//
// It does not care where a picture comes from. A camera module on the ESP32 would call analyze() with its own frames; see
// "A camera on the ESP32" in docs/ARCHITECTURE.md.
#pragma once

#include "../shared/link/device_session.h"
#include "../shared/vision/watcher.h"
#include "alarm_board.h"
#include "status_light.h"

namespace vigil::device {

class Analyst final : public link::FrameAnalyzer {
public:
    Analyst(AlarmBoard& alarmBoard, StatusLight& light);

    void configure(const vision::DetectionSettings& settings) override { watcher_.configure(settings); }
    vision::Verdict analyze(const vision::GrayImage& frame, uint32_t time) override;
    link::DeviceHealth health() override;

    // Nobody is watching now: ends the alarm.
    void rest();

private:
    AlarmBoard& alarmBoard_;
    StatusLight& light_;
    vision::Watcher watcher_;
    uint32_t analysisTime_ = 0;
};

}  // namespace vigil::device
