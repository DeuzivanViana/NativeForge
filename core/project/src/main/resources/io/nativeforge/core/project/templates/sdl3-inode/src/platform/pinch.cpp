#include "platform/pinch.h"

#include <algorithm>
#include <cmath>

namespace inode::platform {
namespace {

constexpr float kClosest = 8;  // pixels between two fingers, below which a ratio means nothing

float distance(ui::Point a, ui::Point b) { return std::max(kClosest, std::hypot(a.x - b.x, a.y - b.y)); }
ui::Point middle(ui::Point a, ui::Point b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }

}  // namespace

std::optional<ui::Zoom> Pinch::handle(const SDL_Event& event) {
    const ui::Point at{event.tfinger.x, event.tfinger.y};
    const auto finger = std::find_if(fingers_.begin(), fingers_.end(), [&event](const Finger& f) { return f.id == event.tfinger.fingerID; });
    switch (event.type) {
        case SDL_EVENT_FINGER_DOWN:
            if (finger == fingers_.end()) fingers_.push_back({event.tfinger.fingerID, at});
            if (fingers_.size() >= 2) active_ = true;
            break;
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (finger != fingers_.end()) fingers_.erase(finger);
            break;
        case SDL_EVENT_FINGER_MOTION: {
            if (finger == fingers_.end()) break;
            const bool zooms = fingers_.size() == 2;
            const ui::Point a = fingers_.front().at, b = fingers_.back().at;
            finger->at = at;
            if (!zooms) break;
            const ui::Point c = fingers_.front().at, d = fingers_.back().at;
            return ui::Zoom{middle(a, b), middle(c, d), distance(c, d) / distance(a, b)};
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            // A new touch: whatever was missed before does not matter any more.
            if (fingers_.size() < 2) active_ = false;
            break;
        default: break;
    }
    return std::nullopt;
}

}  // namespace inode::platform
