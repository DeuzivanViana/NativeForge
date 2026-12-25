#pragma once

#include "chess/move.h"
#include "chess/outcome.h"

namespace nightfile::game {

struct MovePlayed {
    chess::Move move;
    chess::Color by = chess::Color::White;
    bool isCapture = false;
    bool isCastling = false;
    bool givesCheck = false;
};

/// Told about what happens in a game. Sound and saving are observers: the session knows neither.
class GameObserver {
public:
    virtual ~GameObserver() = default;

    virtual void onMovePlayed(const MovePlayed&) {}
    virtual void onMovesTakenBack() {}
    virtual void onGameEnded(const chess::Outcome&) {}
};

}  // namespace nightfile::game
