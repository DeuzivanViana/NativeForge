#pragma once

#include <span>

#include "engine/score.h"
#include "engine/search.h"
#include "game/level.h"

namespace nightfile::engine {

/// How the CPU plays at one level: how far it looks and how often it misjudges what it sees.
struct Difficulty {
    game::Level level;
    SearchLimits limits;
    /// Spread of the random error added to each move's score; 0 always plays the best move found.
    Score judgementError = 0;
};

/// Every level, from the easiest to the hardest. A new level is a new row.
std::span<const Difficulty> difficulties();

/// Names and descriptions of difficulties(), for the screens.
game::LevelList levels();

}  // namespace nightfile::engine
