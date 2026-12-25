#pragma once

#include "game/game_settings.h"

namespace nightfile::ui {

/// What a screen may ask of the program as a whole.
class Navigator {
public:
    virtual ~Navigator() = default;

    virtual void showMenu() = 0;
    virtual void startGame(const game::GameSettings& settings) = 0;
    virtual void resumeSavedGame() = 0;
    virtual void quit() = 0;
};

}  // namespace nightfile::ui
