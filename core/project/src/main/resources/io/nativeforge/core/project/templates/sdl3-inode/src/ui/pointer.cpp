#include "ui/pointer.h"

#include <cmath>

namespace inode::ui {
namespace {

constexpr uint64_t kLongPressMs = 420;
constexpr uint64_t kRestMs = 80;       // a finger this long without moving stopped before it lifted
constexpr float kSwipeSlops = 7;       // the shortest swipe
constexpr float kSwipeSteepness = 2;   // how many times wider than tall it must be

}  // namespace

void Pointer::down(Point at, uint64_t now) {
    pressed_ = true;
    dragging_ = longPressed_ = false;
    start_ = last_ = at;
    downAt_ = lastAt_ = now;
    velocityY_ = 0;
}

Point Pointer::move(Point at, uint64_t now) {
    if (!pressed_ || longPressed_) return {};
    if (!dragging_ && std::hypot(at.x - start_.x, at.y - start_.y) > slop_) dragging_ = true;
    if (!dragging_) return {};
    const Point delta{at.x - last_.x, at.y - last_.y};
    if (now > lastAt_) velocityY_ = velocityY_ * 0.6f + delta.y * 1000.0f / static_cast<float>(now - lastAt_) * 0.4f;
    last_ = at;
    lastAt_ = now;
    return delta;
}

Pointer::Release Pointer::up(uint64_t now) {
    if (!pressed_) return Release::Nothing;
    pressed_ = false;
    if (longPressed_) return Release::Nothing;
    if (!dragging_) return Release::Tap;
    if (now - lastAt_ > kRestMs) velocityY_ = 0;
    const float dx = last_.x - start_.x, dy = last_.y - start_.y;
    const bool swiped = std::fabs(dx) > kSwipeSlops * slop_ && std::fabs(dx) > kSwipeSteepness * std::fabs(dy);
    if (!swiped) return Release::Drag;
    return dx < 0 ? Release::SwipeLeft : Release::SwipeRight;
}

bool Pointer::takeLongPress(uint64_t now) {
    if (!pressed_ || dragging_ || longPressed_ || now - downAt_ < kLongPressMs) return false;
    longPressed_ = true;
    return true;
}

}  // namespace inode::ui
