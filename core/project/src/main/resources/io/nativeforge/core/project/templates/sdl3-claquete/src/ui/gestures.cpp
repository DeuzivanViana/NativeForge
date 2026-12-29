#include "ui/gestures.h"

#include <cmath>
#include <utility>

namespace claquete::ui {
namespace {

constexpr float kSlop = 7;            // units a finger may tremble
constexpr uint64_t kHoldMs = 320, kSpeedMs = 90;

}  // namespace

void Gestures::onPointer(PointerAction action, Point at, uint64_t now) {
    switch (action) {
        case PointerAction::Down:
            finish({});
            down_ = last_ = at;
            downAt_ = now;
            samples_ = {{at, now}};
            tap_ = map_.tapAt(at);
            hold_ = map_.holdAt(at);
            state_ = State::Pressed;
            break;
        case PointerAction::Move: {
            if (state_ == State::Idle || state_ == State::Ignored) return;
            last_ = at;
            samples_.push_back({at, now});
            while (samples_.size() > 2 && now - samples_.front().time > kSpeedMs) samples_.pop_front();
            const Point delta{at.x - down_.x, at.y - down_.y};
            if (state_ == State::Pressed) {
                if (std::hypot(delta.x, delta.y) < kSlop * unit_) return;
                startDrag(map_.dragAt(down_, std::abs(delta.x) > std::abs(delta.y) ? Axis::Across : Axis::Down), down_);
            }
            if (drag_.move) drag_.move(at, delta);
            break;
        }
        case PointerAction::Up: {
            const bool tapped = state_ == State::Pressed;
            const auto tap = std::move(tap_);
            finish(velocity(now));
            if (tapped && tap) tap(at);
            break;
        }
        case PointerAction::Cancel: finish({}); break;
    }
}

void Gestures::update(uint64_t now) {
    if (isWaiting() && now - downAt_ >= kHoldMs) startDrag(std::exchange(hold_, {}), last_);
}

void Gestures::startDrag(Drag drag, Point at) {
    drag_ = std::move(drag);
    hold_ = {};
    state_ = drag_.begin || drag_.move || drag_.end ? State::Dragging : State::Ignored;
    if (drag_.begin) drag_.begin(at);
}

void Gestures::finish(Point velocity) {
    const Drag drag = std::exchange(drag_, {});
    hold_ = {};
    tap_ = nullptr;
    if (std::exchange(state_, State::Idle) == State::Dragging && drag.end) drag.end(velocity);
}

Point Gestures::velocity(uint64_t now) const {
    if (samples_.size() < 2 || now - samples_.back().time > kSpeedMs) return {};
    const Sample &from = samples_.front(), &to = samples_.back();
    const float seconds = static_cast<float>(to.time - from.time) / 1000.0f;
    return seconds < 0.005f ? Point{} : Point{(to.at.x - from.at.x) / seconds, (to.at.y - from.at.y) / seconds};
}

void Gestures::onPinch(const Pinch& pinch) {
    if (!pinch_.move) {
        finish({});
        state_ = State::Ignored;
        pinch_ = map_.pinchAt(pinch.from);
    }
    if (pinch_.move) pinch_.move(pinch);
}

void Gestures::onPinchEnd() {
    const PinchAction pinch = std::exchange(pinch_, {});
    if (pinch.end) pinch.end();
}

}  // namespace claquete::ui
