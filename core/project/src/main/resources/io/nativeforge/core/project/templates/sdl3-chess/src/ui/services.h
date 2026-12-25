#pragma once

#include <functional>

#include "game/level.h"
#include "game/move_advisor.h"
#include "game/saved_game.h"
#include "ui/sound.h"

namespace nightfile::ui {

/// What the screens need from outside. main() chooses the implementations.
struct Services {
    game::MoveAdvisor& opponent;
    game::MoveAdvisor& hintAdvisor;
    game::GameStore& store;
    SoundPlayer& sound;
    game::LevelList levels;
    std::function<bool()> tossCoin;
};

}  // namespace nightfile::ui
