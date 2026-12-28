// The light on the board says how things are: fast blinking, not set up; slow, looking for the phone; a short flash
// every few seconds, watching; always on, an alarm.
#pragma once

#include <cstdint>

namespace vigil::device {

class StatusLight {
public:
    enum class Mode : uint8_t { NotSetUp, Connecting, Watching, Alarm };

    explicit StatusLight(int pin) : pin_(pin) {}

    void begin();
    void show(Mode mode) { mode_ = mode; }
    void update();

private:
    int pin_;
    Mode mode_ = Mode::NotSetUp;
};

}  // namespace vigil::device
