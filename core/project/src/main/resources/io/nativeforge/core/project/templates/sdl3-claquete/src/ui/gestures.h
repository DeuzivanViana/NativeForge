#pragma once

#include <cstdint>
#include <deque>

#include "ui/touch_map.h"

namespace claquete::ui {

// Tells taps, drags, holds and pinches apart, and calls what the touch map has for them.
class Gestures {
public:
    explicit Gestures(const TouchMap& map) : map_(map) {}

    void setUnit(float unit) { unit_ = unit; }
    void onPointer(PointerAction action, Point at, uint64_t now);
    void onPinch(const Pinch& pinch);
    void onPinchEnd();
    // For holding still, which sends no event.
    void update(uint64_t now);
    bool isWaiting() const { return state_ == State::Pressed && hold_.begin; }

    // While a finger is down its handlers may still be called, so what they point at must stay.
    bool isActive() const { return state_ != State::Idle || pinch_.move; }

private:
    enum class State { Idle, Pressed, Dragging, Ignored };
    struct Sample {
        Point at;
        uint64_t time;
    };

    void startDrag(Drag drag, Point at);
    void finish(Point velocity);
    Point velocity(uint64_t now) const;

    const TouchMap& map_;
    float unit_ = 1;
    State state_ = State::Idle;
    Point down_, last_;
    uint64_t downAt_ = 0;
    std::function<void(Point)> tap_;
    Drag drag_, hold_;
    PinchAction pinch_;
    std::deque<Sample> samples_;  // of the last moments, for the speed at the end
};

}  // namespace claquete::ui
