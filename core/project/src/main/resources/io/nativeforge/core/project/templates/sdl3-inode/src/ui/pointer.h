#pragma once

#include <cstdint>

#include "ui/geometry.h"

namespace inode::ui {

// Turns touches into taps, long presses, drags and swipes.
class Pointer {
public:
    enum class Release { Nothing, Tap, Drag, SwipeLeft, SwipeRight };

    // `slop`: how far a finger may move, in pixels, and still tap.
    void setSlop(float pixels) { slop_ = pixels; }

    void down(Point at, uint64_t now);
    // The movement since the last call while dragging, else nothing.
    Point move(Point at, uint64_t now);
    Release up(uint64_t now);
    void cancel() { pressed_ = false; }
    // True once, when the finger has been held still long enough.
    bool takeLongPress(uint64_t now);

    bool pressed() const { return pressed_; }
    Point start() const { return start_; }
    float velocityY() const { return velocityY_; }  // pixels per second at the release

private:
    bool pressed_ = false, dragging_ = false, longPressed_ = false;
    Point start_, last_;
    float slop_ = 12, velocityY_ = 0;
    uint64_t downAt_ = 0, lastAt_ = 0;
};

}  // namespace inode::ui
