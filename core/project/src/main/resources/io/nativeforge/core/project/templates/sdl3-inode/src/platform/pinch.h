#pragma once

#include <SDL3/SDL.h>

#include <optional>
#include <vector>

#include "ui/input.h"

namespace inode::platform {

// Follows the fingers on the screen and turns two of them into a zoom.
class Pinch {
public:
    // `event` in render coordinates.
    std::optional<ui::Zoom> handle(const SDL_Event& event);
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

}  // namespace inode::platform
