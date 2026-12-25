#pragma once

#include <string>
#include <vector>

namespace nightfile::game {

/// What a player needs to know to pick a difficulty level. How it plays is the engine's business.
struct Level {
    std::string name;
    std::string description;
};

using LevelList = std::vector<Level>;

}  // namespace nightfile::game
