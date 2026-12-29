#include "platform/pinch.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace claquete::platform {
namespace {

constexpr float kClosest = 8;  // pixels between two fingers, below which a ratio means nothing

float distance(ui::Point a, ui::Point b) { return std::max(kClosest, std::hypot(a.x - b.x, a.y - b.y)); }
ui::Point middle(ui::Point a, ui::Point b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }
float direction(ui::Point a, ui::Point b) { return std::atan2(b.y - a.y, b.x - a.x); }

}  // namespace

std::optional<ui::Pinch> PinchTracker::handle(const SDL_TouchFingerEvent& event, ui::Point scale) {
    const ui::Point at{event.x * scale.x, event.y * scale.y};
    const auto finger = std::find_if(fingers_.begin(), fingers_.end(), [&event](const Finger& f) { return f.id == event.fingerID; });
    switch (event.type) {
        case SDL_EVENT_FINGER_DOWN:
            if (finger == fingers_.end()) fingers_.push_back({event.fingerID, at});
            if (fingers_.size() >= 2) active_ = true;
            break;
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (finger != fingers_.end()) fingers_.erase(finger);
            break;
        case SDL_EVENT_FINGER_MOTION: {
            if (finger == fingers_.end()) break;
            const bool pinches = fingers_.size() == 2;
            const ui::Point a = fingers_.front().at, b = fingers_.back().at;
            finger->at = at;
            if (!pinches) break;
            const ui::Point c = fingers_.front().at, d = fingers_.back().at;
            constexpr float kPi = std::numbers::pi_v<float>;
            return ui::Pinch{middle(a, b), middle(c, d), distance(c, d) / distance(a, b), std::remainder(direction(c, d) - direction(a, b), 2 * kPi) * 180 / kPi};
        }
        default: break;
    }
    return std::nullopt;
}

}  // namespace claquete::platform
