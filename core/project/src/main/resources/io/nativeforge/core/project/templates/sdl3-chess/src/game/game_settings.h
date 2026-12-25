#pragma once

#include "chess/piece.h"
#include "game/chess_clock.h"

namespace nightfile::game {

/// What the player chooses before a game.
struct GameSettings {
    int level = 0;
    chess::Color playerColor = chess::Color::White;
    TimeControl timeControl;

    bool operator==(const GameSettings&) const = default;
};

}  // namespace nightfile::game
