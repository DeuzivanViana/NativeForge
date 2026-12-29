#pragma once

#include <SDL3/SDL.h>

#include <optional>
#include <vector>

#include "ui/input.h"

namespace claquete::platform {

// Follows the fingers on the screen and turns two of them into a pinch.
class PinchTracker {
public:
    // `scale` turns the window's coordinates, from 0 to 1 for fingers, into pixels.
    std::optional<ui::Pinch> handle(const SDL_TouchFingerEvent& event, ui::Point scale);
    // A new touch: whatever was missed before does not matter any more.
    void onTouchDown() {
        if (fingers_.size() < 2) active_ = false;
    }
    // From the second finger until all are up: SDL also reports the first one as a mouse, which means nothing then.
    bool isActive() const { return active_; }

private:
    struct Finger {
        SDL_FingerID id;
        ui::Point at;
    };
    std::vector<Finger> fingers_;
    bool active_ = false;
};

}  // namespace claquete::platform
