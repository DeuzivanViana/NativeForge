#include "analyst.h"

#include <Arduino.h>
#include <WiFi.h>

#include <algorithm>

#include "../../config.h"

namespace vigil::device {

Analyst::Analyst(AlarmBoard& alarmBoard, StatusLight& light)
    : alarmBoard_(alarmBoard), light_(light), watcher_({config::kGridSide, config::kWindowsPerFrame}) {}

vision::Verdict Analyst::analyze(const vision::GrayImage& frame, uint32_t time) {
    const uint32_t start = millis();
    const vision::Verdict verdict = watcher_.look(frame, time, alarmBoard_.heat());
    analysisTime_ = millis() - start;
    alarmBoard_.report(verdict.alarm.kind);
    light_.show(verdict.alarm.active ? StatusLight::Mode::Alarm : StatusLight::Mode::Watching);
    return verdict;
}

link::DeviceHealth Analyst::health() {
    link::DeviceHealth health;
    health.freeMemory = ESP.getFreeHeap();
    health.analysisTime = static_cast<uint16_t>(std::min<uint32_t>(analysisTime_, UINT16_MAX));
    health.signal = static_cast<int8_t>(WiFi.RSSI());
    health.heat = alarmBoard_.heat();
    return health;
}

void Analyst::rest() {
    alarmBoard_.report(vision::Kind::None);
    light_.show(StatusLight::Mode::Connecting);
}

}  // namespace vigil::device
