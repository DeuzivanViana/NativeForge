#pragma once

#include <optional>
#include <vector>

#include "edit/placement.h"

namespace claquete::edit {

// Times worth stopping at: edges of clips, beats of the music, the playhead. Without those of `moving`.
std::vector<Micros> snapTargets(const Project& project, ClipId moving, Micros playhead);

struct Snap {
    Micros time;                    // where to go
    std::optional<Micros> target;   // what it stuck to, for a guide line
};

// The time, or the nearest target within `reach`.
Snap snap(const std::vector<Micros>& targets, Micros time, Micros reach);
// For a clip that moves: either of its edges may stick. `time` is the new start.
Snap snapClip(const std::vector<Micros>& targets, Micros start, Micros duration, Micros reach);

}  // namespace claquete::edit
